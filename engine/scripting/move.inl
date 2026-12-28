// Lets scripts move players: player_move, player_jump, SetGravity, SetAutoJump. We replace the game's functions once a
// script asks, and they do their own work whenever no script answers. While hosting this covers every player. On
// somebody else's server it covers us, with the mods that server also runs.
struct Moves {
    bool move = false, jump = false, hop = false;
    double gravity = 0;
};

static Moves g_moves[2];  // of server scripts, of client scripts
static void *g_jumpHeld, *g_fell;

static struct {
    void* comp = nullptr;
    Vec3 accel{};
} g_stockAir;

static void (*oCalcVelocity)(void*, float, float, bool, float);
static bool (*oDoJump)(void*, bool);
static Vec3* (*oAirControl)(void*, Vec3*, float, float, const Vec3*);
static float (*oGravity)(void*);
static void (*oJump)(void*), (*oStopJumping)(void*);

static Moves* Mover(void* comp, script::Engine** e) {
    void* owner = At<void*>(comp, off::CharacterOwner);
    if (!owner) return nullptr;
    const uint8_t role = At<uint8_t>(owner, off::LocalRole);
    if (g_host && role == 3) {
        *e = &g_engine;
        return &g_moves[0];
    }
    if (!g_host && role == 2 && g_api->joined()) {
        *e = &g_client;
        return &g_moves[1];
    }
    return nullptr;
}

static bool Mine(void* owner) {
    void *c, *m;
    return g_api->player(&c, &m) && c == owner;
}

static bool Hopping(void* comp, const Moves& m) {
    return m.hop && g_jumpHeld && g_jumpHeld == At<void*>(comp, off::CharacterOwner);
}

static int Id(void* owner) {
    if (!g_host) return 1;
    void* pc = At<void*>(owner, off::PawnController);
    return pc ? Find(0, pc).id : 0;
}

static void hkCalcVelocity(void* c, float dt, float friction, bool fluid, float braking) {
    const uint8_t mode = At<uint8_t>(c, off::MovementMode);
    const bool ground = mode == 1 || mode == 2, air = mode == 3;
    script::Engine* e;
    Moves* m = Mover(c, &e);
    if (m && m->move && (ground || air) && !fluid && dt >= 1e-6f && At<void*>(c, off::UpdatedComponent) &&
        !At<uint8_t>(c, off::HasRootMotion) && !(At<uint8_t>(c, off::Flags309) & 4)) {
        void* owner = At<void*>(c, off::CharacterOwner);
        const Vec3 a = At<Vec3>(c, off::Acceleration);
        Vec3& v = At<Vec3>(c, off::Velocity);
        const double len = std::hypot(a.x, a.y);
        script::Step s{};
        s.id = Id(owner);
        s.mine = Mine(owner);
        s.ground = ground;
        s.landed = ground && g_fell == c;
        s.jump = g_jumpHeld == owner;
        s.duck = s.mine && Get<bool>(c, "IsCrouching");
        s.dt = dt;
        s.speed = double(Virt<float (*)(void*)>(c, off::GetMaxSpeedSlot)(c)) *
                  At<float>(c, off::AnalogInputModifier);  // the game's own, so sprint, crouch, stamina, injuries and
                                                           // weight keep working
        if (len > 1e-6) {
            s.wx = a.x / len;
            s.wy = a.y / len;
        }
        if (void* pc = At<void*>(owner, off::PawnController)) {
            const double yaw = At<Vec3>(pc, off::ControlRotation).y * 3.14159265358979 / 180;
            s.forward = s.wx * cos(yaw) + s.wy * sin(yaw);
            s.side = s.wy * cos(yaw) - s.wx * sin(yaw);
        }
        s.v[0] = v.x;
        s.v[1] = v.y;
        s.v[2] = v.z;
        if (air) g_fell = c;
        ++g_busy;
        const bool used = s.id && e->Move(s);
        --g_busy;
        if (used) {
            v = {s.v[0], s.v[1], s.v[2]};
            return;
        }
        if (air && g_stockAir.comp == c)
            At<Vec3>(c, off::Acceleration) = g_stockAir.accel;  // nobody wanted the raw input after all
    }
    oCalcVelocity(c, dt, friction, fluid, braking);
}

static bool hkDoJump(void* c, bool replaying) {
    script::Engine* e;
    Moves* m = Mover(c, &e);
    const Vec3 b = At<Vec3>(c, off::Velocity);
    const bool ok = oDoJump(c, replaying);
    if (!ok || !m || !m->jump) return ok;
    void* owner = At<void*>(c, off::CharacterOwner);
    Vec3& v = At<Vec3>(c, off::Velocity);
    const double before[3] = {b.x, b.y, b.z};
    double now[3] = {v.x, v.y, v.z};
    const int id = Id(owner);
    ++g_busy;
    if (id && e->Jump(id, Mine(owner), before, now)) v = {now[0], now[1], now[2]};
    --g_busy;
    return ok;
}

// The game scales input down in the air; player_move gets it raw.
static Vec3* hkAirControl(void* c, Vec3* out, float dt, float control, const Vec3* accel) {
    oAirControl(c, out, dt, control, accel);
    script::Engine* e;
    if (Moves* m = Mover(c, &e); m && m->move) {
        g_stockAir = {c, *out};
        *out = *accel;
    }
    return out;
}

static float hkGravity(void* c) {
    script::Engine* e;
    if (Moves* m = At<uint8_t>(c, off::MovementMode) == 3 ? Mover(c, &e) : nullptr; m && m->gravity > 0)
        return float(-m->gravity);
    return oGravity(c);
}

static void hkJump(void* ch) {
    g_jumpHeld = ch;
    oJump(ch);
}

static void hkStopJumping(void* ch) {
    if (g_jumpHeld == ch) g_jumpHeld = nullptr;
    oStopJumping(ch);
}

static void BeforeMove(void* comp) {
    g_fell = nullptr;
    script::Engine* e;
    const Moves* m = Mover(comp, &e);
    if (!m || !Hopping(comp, *m) || At<uint8_t>(comp, off::MovementMode) != 1) return;
    void* owner = At<void*>(comp, off::CharacterOwner);
    At<uint8_t>(owner, off::JumpFlags) |= 8;
    At<float>(owner, off::JumpKeyHoldTime) = 0;  // same as pressing jump again
}

static void MoveHooks() {
    static bool done;
    if (std::exchange(done, true)) return;

    const struct {
        off::Slot s;
        void* f;
        void** o;
    } all[] = {{off::GetGravityZ, (void*)hkGravity, (void**)&oGravity},
               {off::DoJump, (void*)hkDoJump, (void**)&oDoJump},
               {off::CalcVelocity, (void*)hkCalcVelocity, (void**)&oCalcVelocity},
               {off::GetAirControl, (void*)hkAirControl, (void**)&oAirControl},
               {off::Jump, (void*)hkJump, (void**)&oJump},
               {off::StopJumping, (void*)hkStopJumping, (void**)&oStopJumping}};

    for (auto& h : all)
        if (!g_api->hook(g_self, h.s.vtable, h.s.offset, h.s.expected, h.f, h.o))
            g_api->log(g_self, "player movement cannot be changed");
}
