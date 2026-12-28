// Loads a MikuMikuDance model (.pmd) and poses it from the positions of the player's bones. It makes no engine calls,
// so a test can run it alone. Space: centimetres, X forward, Y right, Z up. It reads only bone positions, so
// differences in bone axes have no effect.
#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "../../sdk/unchained.h"

namespace rig {
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }

inline double Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

inline double Len(Vec3 a) { return std::sqrt(Dot(a, a)); }

inline Vec3 Norm(Vec3 a) {
    const double l = Len(a);
    return l > 1e-9 ? a * (1 / l) : Vec3{0, 0, 1};
}

struct Quat {
    double x = 0, y = 0, z = 0, w = 1;
};

inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline Quat Conj(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

inline Vec3 Rot(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z}, t = Cross(u, v) * 2;
    return v + t * q.w + Cross(u, t);
}

inline Quat Unit(Quat q) {
    const double l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-9 ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : Quat{};
}

// Shortest rotation taking direction a to b.
inline Quat Between(Vec3 a, Vec3 b) {
    a = Norm(a);
    b = Norm(b);
    const double d = Dot(a, b);
    if (d < -0.99999) {
        Vec3 p = Cross(a, std::abs(a.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
        p = Norm(p);
        return {p.x, p.y, p.z, 0};
    }
    const Vec3 c = Cross(a, b);
    return Unit({c.x, c.y, c.z, 1 + d});
}

inline Quat Mix(Quat a, Quat b, double t) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
    return Unit({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

// Orientation whose Z is `main` and whose Y is as close to `side` as possible.
inline Quat Frame(Vec3 main, Vec3 side) {
    const Vec3 z = Norm(main), x = Norm(Cross(side, z)), y = Cross(z, x);
    const double tr = x.x + y.y + z.z;
    Quat q;
    if (tr > 0) {
        const double s = std::sqrt(tr + 1) * 2;
        q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, s / 4};
    } else if (x.x > y.y && x.x > z.z) {
        const double s = std::sqrt(1 + x.x - y.y - z.z) * 2;
        q = {s / 4, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (y.y > z.z) {
        const double s = std::sqrt(1 + y.y - x.x - z.z) * 2;
        q = {(y.x + x.y) / s, s / 4, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        const double s = std::sqrt(1 + z.z - x.x - y.y) * 2;
        q = {(z.x + x.z) / s, (z.y + y.z) / s, s / 4, (x.y - y.x) / s};
    }
    return Unit(q);
}

// ---- the player's skeleton ----------------------------------------------------------------------
enum Joint {
    Spine,
    Neck,
    Head,
    EyeL,
    EyeR,
    // left side, then the same for the right
    Arm,
    Fore,
    Hand,
    Th0,
    Th1,
    Th2,
    In1,
    In2,
    In3,
    Mi1,
    Mi2,
    Mi3,
    Ri1,
    Ri2,
    Ri3,
    Li1,
    Li2,
    Li3,
    Thigh,
    Calf,
    Foot,
    Toe,
    RightArm,
    JointCount = RightArm + (Toe - Arm + 1)
};

constexpr int Side = RightArm - Arm;

inline const char* JointName(int j) {
    static const char* n[] = {"SK_Spine",      "SK_Neck",       "SK_Head",       "SK_EyeJoint_L", "SK_EyeJoint_R",
                              "SK_L_UpperArm", "SK_L_Forearm",  "SK_L_Hand",     "SK_L_Finger0",  "SK_L_Finger01",
                              "SK_L_Finger02", "SK_L_Finger11", "SK_L_Finger12", "SK_L_Finger13", "SK_L_Finger21",
                              "SK_L_Finger22", "SK_L_Finger23", "SK_L_Finger31", "SK_L_Finger32", "SK_L_Finger33",
                              "SK_L_Finger41", "SK_L_Finger42", "SK_L_Finger43", "SK_L_Thigh",    "SK_L_Calf",
                              "SK_L_Foot",     "SK_L_Toe0",     "SK_R_UpperArm", "SK_R_Forearm",  "SK_R_Hand",
                              "SK_R_Finger0",  "SK_R_Finger01", "SK_R_Finger02", "SK_R_Finger11", "SK_R_Finger12",
                              "SK_R_Finger13", "SK_R_Finger21", "SK_R_Finger22", "SK_R_Finger23", "SK_R_Finger31",
                              "SK_R_Finger32", "SK_R_Finger33", "SK_R_Finger41", "SK_R_Finger42", "SK_R_Finger43",
                              "SK_R_Thigh",    "SK_R_Calf",     "SK_R_Foot",     "SK_R_Toe0"};
    static_assert(std::size(n) == JointCount);
    return n[j];
}

using Pose = std::array<Vec3, JointCount>;

struct Frames {
    Quat pelvis, chest, head;
};

inline Frames BodyFrames(const Pose& p) {
    const Vec3 hips = (p[Thigh] + p[Thigh + Side]) * 0.5, shoulders = (p[Arm] + p[Arm + Side]) * 0.5,
               eyes = (p[EyeL] + p[EyeR]) * 0.5;
    return {Frame(p[Spine] - hips + (p[Neck] - p[Spine]) * 0.3, p[Thigh + Side] - p[Thigh]),
            Frame(shoulders - p[Spine], p[Arm + Side] - p[Arm]), Frame(eyes - p[Head], p[EyeR] - p[EyeL])};
}

// ---- model --------------------------------------------------------------------------------------
struct Bone {
    std::wstring name;
    int parent;
    Vec3 rest;
};

struct Vertex {
    Vec3 pos, normal;
    uint16_t a, b;
    float wa;
};

struct Section {
    float color[3];
    std::vector<Vertex> verts;
    std::vector<int> tris;
};  // linear colour; each face has a copy for either side

using Sampler = std::function<bool(const std::string& file, double u, double v, float rgb[3])>;

struct Model {
    std::vector<Bone> bones;
    std::vector<int> order;
    std::vector<Section> sections;
    double legLength = 0, ankle = 0;

    int Find(const wchar_t* n) const {
        for (size_t i = 0; i < bones.size(); ++i)
            if (bones[i].name == n) return int(i);
        return -1;
    }
};

inline float Linear(float c) {
    c = std::clamp(c, 0.f, 1.f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline std::optional<Model> LoadPmd(const std::wstring& path, const Sampler& sample, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    size_t o = 0;
    bool bad = false;
    auto get = [&]<class T>(T) {
        T v{};
        if (d.size() - o < sizeof(T))
            bad = true;
        else {
            memcpy(&v, d.data() + o, sizeof(T));
            o += sizeof(T);
        }
        return v;
    };
    auto f32 = [&] {
        const float v = get(0.f);
        if (!std::isfinite(v)) bad = true;
        return v;
    };
    auto text = [&](size_t n) {
        std::string s;
        if (d.size() - o < n) {
            bad = true;
            return s;
        }
        s.assign(d.data() + o, n);
        o += n;
        s.resize(strlen(s.c_str()));
        return s;
    };
    auto vec = [&] {
        const double x = f32(), y = f32(), z = f32();
        return Vec3{-z, -x, y};
    };  // MMD: Y up, facing -Z, left at +X
    auto fail = [&](const char* e) {
        error = e;
        return std::nullopt;
    };
    if (d.size() < 283 || memcmp(d.data(), "Pmd", 3)) return fail("not a .pmd model");
    o = 283;

    struct V {
        Vertex v;
        float u, w;
    };

    const uint32_t nv = get(0u);
    if (bad || nv > 65535) return fail("too many vertices");
    std::vector<V> verts(nv);
    for (auto& v : verts) {
        v.v.pos = vec();
        v.v.normal = Norm(vec());
        v.u = f32();
        v.w = f32();
        v.v.a = get(uint16_t{});
        v.v.b = get(uint16_t{});
        v.v.wa = std::min<int>(get(uint8_t{}), 100) / 100.f;
        get(uint8_t{});
    }
    const uint32_t ni = get(0u);
    if (bad || ni > 1000000 || ni % 3) return fail("bad triangle list");
    std::vector<uint16_t> idx(ni);
    for (auto& i : idx)
        if ((i = get(uint16_t{})) >= nv) bad = true;
    const uint32_t nm = get(0u);
    if (bad || nm > 500) return fail("damaged file");

    Model m;
    size_t at = 0;
    auto section = [&](const float srgb[3]) -> Section& {
        const float c[3] = {Linear(srgb[0]), Linear(srgb[1]), Linear(srgb[2])};
        for (auto& s : m.sections)
            if (!memcmp(s.color, c, sizeof c)) return s;
        m.sections.push_back({{c[0], c[1], c[2]}, {}, {}});
        return m.sections.back();
    };
    // Unreal draws the side from which cross(b-a, c-a) points away, so pick the winding from the normals and add the
    // back face too.
    constexpr size_t kMost = 3000000;
    size_t made = 0;  // damaged or hostile files must not fill the memory
    auto triangle = [&](Section& s, const Vertex& a, Vertex b, Vertex c) {
        if (Dot(Cross(b.pos - a.pos, c.pos - a.pos), a.normal + b.normal + c.normal) > 0) std::swap(b, c);
        if ((made += 6) > kMost) return;
        const int n = int(s.verts.size());
        for (Vertex v : {a, b, c}) s.verts.push_back(v);
        for (Vertex v : {a, c, b}) {
            v.normal = v.normal * -1;
            s.verts.push_back(v);
        }
        for (int i = 0; i < 6; ++i) s.tris.push_back(n + i);
    };
    for (uint32_t k = 0; k < nm; ++k) {
        float c[3];
        for (float& x : c) x = f32();
        const float alpha = f32();
        for (int i = 0; i < 4; ++i) f32();
        for (float& x : c) x = std::min(1.f, x * 0.6f + f32());  // MMD's default light: diffuse * 0.6 + ambient
        get(uint8_t{});
        get(uint8_t{});
        const uint32_t n = get(0u);
        std::string tex = text(20);
        if (bad || n % 3 || n > ni - at) return fail("damaged file");
        tex = tex.substr(0, tex.find('*'));
        float probe[3];
        const bool textured = !tex.empty() && sample && sample(tex, 0.5, 0.5, probe);
        // There is no usable textured material in the game, so textures become small flat triangles in a few colours.
        const int cut = !textured ? 1 : n < 1500 ? 8 : n < 9000 ? 2 : 1;
        for (uint32_t t = 0; t < n && alpha > 0.05f; t += 3) {
            const V *p = &verts[idx[at + t]], *q = &verts[idx[at + t + 1]], *r = &verts[idx[at + t + 2]];
            auto lerp = [&](int i, int j, double& u, double& w) {
                const double y = double(i) / cut, z = double(j) / cut, x = 1 - y - z;
                Vertex v = x >= y && x >= z ? p->v : y >= z ? q->v : r->v;
                v.pos = p->v.pos * x + q->v.pos * y + r->v.pos * z;
                v.normal = Norm(p->v.normal * x + q->v.normal * y + r->v.normal * z);
                u += (p->u * x + q->u * y + r->u * z) / 3;
                w += (p->w * x + q->w * y + r->w * z) / 3;
                return v;
            };
            for (int i = 0; i < cut; ++i)
                for (int j = 0; i + j < cut; ++j)
                    for (int up = 0; up < 2; ++up) {
                        if (up && i + j + 2 > cut) continue;
                        double u = 0, w = 0;
                        const Vertex a = up ? lerp(i + 1, j, u, w) : lerp(i, j, u, w),
                                     b = up ? lerp(i + 1, j + 1, u, w) : lerp(i + 1, j, u, w),
                                     e = up ? lerp(i, j + 1, u, w) : lerp(i, j + 1, u, w);
                        float col[3] = {c[0], c[1], c[2]}, s[3];
                        if (textured && sample(tex, u, w, s))
                            for (int x = 0; x < 3; ++x) col[x] = std::round(std::min(1.f, c[x]) * s[x] * 5) / 5;
                        triangle(section(col), a, b, e);
                    }
        }
        at += n;
    }
    if (made > kMost) return fail("too detailed");
    // Joining equal corners again keeps the per-frame work small.
    for (auto& s : m.sections) {
        std::map<std::array<double, 9>, int> seen;
        std::vector<Vertex> out;
        for (int& i : s.tris) {
            const Vertex& v = s.verts[i];
            const auto [it, isNew] = seen.try_emplace(
                {v.pos.x, v.pos.y, v.pos.z, v.normal.x, v.normal.y, v.normal.z, double(v.a), double(v.b), v.wa},
                int(out.size()));
            if (isNew) out.push_back(v);
            i = it->second;
        }
        s.verts = std::move(out);
    }

    const int nb = get(uint16_t{});
    if (bad || !nb || nb > 2000) return fail("no skeleton");
    for (int i = 0; i < nb; ++i) {
        const std::string n = text(20);
        wchar_t w[64]{};
        MultiByteToWideChar(932, 0, n.c_str(), -1, w, 63);
        const int parent = get(uint16_t{});
        get(uint16_t{});
        get(uint8_t{});
        get(uint16_t{});
        m.bones.push_back({w, parent < nb && parent != i ? parent : -1, vec()});
    }
    if (bad) return fail("damaged file");
    for (auto& s : m.sections)
        for (auto& v : s.verts)
            if (v.a >= nb || v.b >= nb) return fail("damaged file");
    std::vector<char> done(nb);
    for (bool any = true; any;) {
        any = false;
        for (int i = 0; i < nb; ++i)
            if (!done[i] && (m.bones[i].parent < 0 || done[m.bones[i].parent])) {
                done[i] = 1;
                m.order.push_back(i);
                any = true;
            }
    }
    if (int(m.order.size()) != nb) return fail("bones form a loop");
    for (auto n : {L"上半身", L"首", L"頭", L"下半身", L"左腕", L"左ひじ", L"左手首", L"右腕", L"右ひじ", L"右手首",
                   L"左足", L"左ひざ", L"左足首", L"右足", L"右ひざ", L"右足首"})
        if (m.Find(n) < 0) return fail("the model lacks the standard MikuMikuDance bones");
    const Vec3 hip = m.bones[m.Find(L"左足")].rest, knee = m.bones[m.Find(L"左ひざ")].rest,
               foot = m.bones[m.Find(L"左足首")].rest;
    m.legLength = Len(knee - hip) + Len(foot - knee);
    m.ankle = foot.z;
    if (m.legLength < 0.01) return fail("the model has no legs");
    return m;
}

// ---- posing -------------------------------------------------------------------------------------
class Actor {
public:
    Actor(Model m, const Pose& rest) : model(std::move(m)), rest_(BodyFrames(rest)) {
        scale = (Len(rest[Calf] - rest[Thigh]) + Len(rest[Foot] - rest[Calf])) / model.legLength;
        lift_ = model.ankle * scale - rest[Foot].z;
        const size_t n = model.bones.size();
        q_.resize(n);
        p_.resize(n);
        kind_.resize(n);
        hair_.resize(n);
        hairPrev_.resize(n);
        child_.assign(n, -1);
        for (size_t i = 0; i < n; ++i)
            if (const int p = model.bones[i].parent; p >= 0 && child_[p] < 0) child_[p] = int(i);
        auto set = [&](const wchar_t* name, Kind k, int side = 0, int joint = 0) {
            if (const int i = model.Find(name); i >= 0) kind_[i] = {k, side, joint};
        };
        set(L"センター", Root);
        set(L"下半身", Pelvis);
        set(L"上半身", Chest);
        set(L"首", NeckHalf);
        set(L"頭", HeadBone);
        const wchar_t *side[] = {L"左", L"右"}, *digit[] = {L"１", L"２", L"３"},
                      *finger[] = {L"人指", L"中指", L"薬指", L"小指"};
        for (int s = 0; s < 2; ++s) {
            const std::wstring l = side[s];
            const int j = s * Side;
            set((l + L"腕").c_str(), UpperArm, s);
            set((l + L"ひじ").c_str(), LowerArm, s);
            set((l + L"手捩").c_str(), WristTwist, s);
            set((l + L"手首").c_str(), HandBone, s);
            set((l + L"足").c_str(), UpperLeg, s);
            set((l + L"ひざ").c_str(), LowerLeg, s);
            set((l + L"足首").c_str(), FootBone, s);
            set((l + L"ｽｶｰﾄ前").c_str(), Skirt, s);
            set((l + L"ｽｶｰﾄ後").c_str(), Skirt, s);
            for (int k = 0; k < 2; ++k) {
                set((l + L"親指" + digit[k]).c_str(), Finger, s, j + Th0 + k);
                for (int f = 0; f < 4; ++f) set((l + finger[f] + digit[k]).c_str(), Finger, s, j + In1 + f * 3 + k);
            }
            limb_[s].arm = model.Find((l + L"腕").c_str());
            limb_[s].elbow = model.Find((l + L"ひじ").c_str());
            limb_[s].hand = model.Find((l + L"手首").c_str());
            limb_[s].hip = model.Find((l + L"足").c_str());
            limb_[s].knee = model.Find((l + L"ひざ").c_str());
            limb_[s].foot = model.Find((l + L"足首").c_str());
            limb_[s].index = model.Find((l + L"人指１").c_str());
            limb_[s].little = model.Find((l + L"小指１").c_str());
            limb_[s].middle = model.Find((l + L"中指１").c_str());
        }
        for (size_t i = 0; i < n; ++i)
            if (kind_[i].k == Follow &&
                (model.bones[i].name.starts_with(L"左髪") || model.bones[i].name.starts_with(L"右髪")))
                kind_[i].k = Hair;
        pelvis_ = model.Find(L"下半身");
        chest_ = model.Find(L"上半身");
    }

    // Poses the model. `g` is relative to the character; root/rootRot place the character in the world so hair can lag
    // behind.
    void Update(const Pose& g, Vec3 root, Quat rootRot, double dt) {
        const Frames now = BodyFrames(g);
        const Quat pelvis = now.pelvis * Conj(rest_.pelvis), chest = now.chest * Conj(rest_.chest),
                   head = now.head * Conj(rest_.head);
        auto R = [&](int b) { return model.bones[b].rest; };
        // Put the hips where the player's hips are.
        const Vec3 hips = (g[Thigh] + g[Thigh + Side]) * 0.5 + Vec3{0, 0, lift_},
                   myHips = (R(limb_[0].hip) + R(limb_[1].hip)) * 0.5;
        auto fromHips = [&](Vec3 rest) { return hips + Rot(pelvis, rest - myHips) * scale; };
        Vec3 elbow[2], wrist[2], knee[2], ankle[2];
        auto bend = [&](Vec3 a, Vec3 mid, Vec3 end, double l1, double l2, Vec3& outMid,
                        Vec3& outEnd) {  // two-bone IK, bending the way the player does
            Vec3 d = end - a;
            const double full = l1 + l2, len = std::clamp(Len(d), std::abs(l1 - l2) + 0.01, full * 0.9995);
            d = Norm(d);
            const double along = (l1 * l1 - l2 * l2 + len * len) / (2 * len),
                         out = std::sqrt(std::max(0.0, l1 * l1 - along * along));
            Vec3 pole = mid - a;
            pole = pole - d * Dot(pole, d);
            outMid = a + d * along + Norm(pole) * out;
            outEnd = a + d * len;
        };
        dt = std::clamp(dt, 0.0, 1 / 30.0);
        const Vec3 moved = root - lastRoot_;
        const bool jumpCut = !started_ || Len(moved) > 300;
        lastRoot_ = root;
        started_ = true;

        for (int b : model.order) {
            const int par = model.bones[b].parent;
            const Kind k = kind_[b].k;
            const int s = kind_[b].side, j = s * Side;
            const Quat pq = par >= 0 ? q_[par] : pelvis;
            Quat& q = q_[b];
            Vec3& p = p_[b];
            p = par >= 0 ? p_[par] + Rot(pq, R(b) - R(par)) * scale : fromHips(R(b));
            q = pq;
            auto aim = [&](int next, Vec3 dir) { return Between(Rot(pq, R(next) - R(b)), dir) * pq; };
            switch (k) {
                case Root:
                    p = fromHips(R(b));
                    q = pelvis;
                    break;
                case Pelvis:
                    p = fromHips(R(b));
                    q = pelvis;
                    break;
                case Chest:
                    p = fromHips(R(b));
                    q = chest;
                    break;
                case NeckHalf:
                    q = Mix(chest, head, 0.5);
                    break;
                case HeadBone:
                    q = head;
                    break;
                case UpperArm:
                    bend(p, g[Fore + j] + (p - g[Arm + j]) * 0.5, g[Hand + j], Len(R(limb_[s].elbow) - R(b)) * scale,
                         Len(R(limb_[s].hand) - R(limb_[s].elbow)) * scale, elbow[s], wrist[s]);
                    q = aim(limb_[s].elbow, elbow[s] - p);
                    break;
                case LowerArm:
                    q = aim(limb_[s].hand, wrist[s] - p);
                    break;
                case WristTwist:
                    q = Mix(pq, HandRotation(g, s, pq), 0.5);
                    break;
                case HandBone:
                    q = HandRotation(g, s, pq);
                    break;
                case Finger:
                    if (child_[b] >= 0) q = aim(child_[b], g[kind_[b].joint + 1] - g[kind_[b].joint]);
                    break;
                case UpperLeg:
                    bend(p, g[Calf + j], g[Foot + j] + Vec3{0, 0, lift_}, Len(R(limb_[s].knee) - R(b)) * scale,
                         Len(R(limb_[s].foot) - R(limb_[s].knee)) * scale, knee[s], ankle[s]);
                    q = aim(limb_[s].knee, knee[s] - p);
                    break;
                case LowerLeg:
                    q = aim(limb_[s].foot, ankle[s] - p);
                    break;
                case FootBone: {  // turn with the toes; both feet point forward and slightly down at rest
                    const Vec3 side = Rot(pq, {0, 1, 0});
                    q = Frame(g[Toe + j] - g[Foot + j], side) * Conj(Frame({15.9, 0, -8.6}, {0, 1, 0}));
                    break;
                }
                case Skirt:
                    q = Mix(pelvis, Between(Rot(pelvis, {0, 0, -1}), g[Calf + j] - g[Thigh + j]) * pelvis, 0.6);
                    break;
                case Hair:
                    Swing(b, par, root, rootRot, dt, jumpCut, moved, head, hips);
                    break;
                default:
                    break;
            }
        }
    }

    // Positions and normals of one section after Update.
    void Skin(const Section& s, std::vector<Vec3>& pos, std::vector<Vec3>& nrm) const {
        pos.resize(s.verts.size());
        nrm.resize(s.verts.size());
        for (size_t i = 0; i < s.verts.size(); ++i) {
            const Vertex& v = s.verts[i];
            auto at = [&](int b) { return p_[b] + Rot(q_[b], v.pos - model.bones[b].rest) * scale; };
            if (v.wa >= 0.999f || v.a == v.b) {
                pos[i] = at(v.a);
                nrm[i] = Rot(q_[v.a], v.normal);
            } else if (v.wa <= 0.001f) {
                pos[i] = at(v.b);
                nrm[i] = Rot(q_[v.b], v.normal);
            } else {
                const double w = v.wa;
                pos[i] = at(v.a) * w + at(v.b) * (1 - w);
                nrm[i] = Norm(Rot(q_[v.a], v.normal) * w + Rot(q_[v.b], v.normal) * (1 - w));
            }
        }
    }

    Vec3 BonePos(const wchar_t* n) const { return p_[model.Find(n)]; }

    const Model model;
    double scale = 1;

private:
    enum Kind {
        Follow,
        Root,
        Pelvis,
        Chest,
        NeckHalf,
        HeadBone,
        UpperArm,
        LowerArm,
        WristTwist,
        HandBone,
        Finger,
        UpperLeg,
        LowerLeg,
        FootBone,
        Skirt,
        Hair
    };

    struct Info {
        Kind k = Follow;
        int side = 0, joint = 0;
    };

    struct Limb {
        int arm, elbow, hand, hip, knee, foot, index, little, middle;
    };

    Quat HandRotation(const Pose& g, int s, Quat fallback) const {
        const Limb& l = limb_[s];
        const int j = s * Side;
        if (l.index < 0 || l.little < 0 || l.middle < 0) return fallback;
        const Vec3 h = model.bones[l.hand].rest;
        const Quat mine = Frame(model.bones[l.middle].rest - h, model.bones[l.little].rest - model.bones[l.index].rest);
        return Frame(g[Mi1 + j] - g[Hand + j], g[Li1 + j] - g[In1 + j]) * Conj(mine);
    }

    // Twin tails: each bone is a weight on a string. A pull leads it to the styled shape, which mostly hangs straight
    // down at any tilt of the head. It feels only part of the running speed, so the tails trail at an angle.
    void Swing(int b, int par, Vec3 root, Quat rootRot, double dt, bool reset, Vec3 moved, Quat head, Vec3 hips) {
        if (par < 0 || kind_[par].k != Hair) return;  // the head holds the first bone
        const Vec3 link = (model.bones[b].rest - model.bones[par].rest) * scale, from = p_[par];
        const Vec3 facing = Rot(head, {1, 0, 0}),
                   yawOnly = Rot(Mix(Between({1, 0, 0}, {facing.x, facing.y, 0}), head, 0.25), link);
        const Vec3 styled = root + Rot(rootRot, from + yawOnly);
        Vec3 &x = hair_[b], &old = hairPrev_[b];
        if (reset)
            x = old = styled;
        else {
            x = x + moved * 0.8;
            old = old + moved * 0.8;
        }
        const Vec3 was = x;
        x = x + (x - old) * std::exp(-9 * dt) + (styled - x) * std::min(1.0, 60 * dt * dt);
        old = was;  // damped spring
        Vec3 l = Rot(Conj(rootRot), x - root);
        l = from + Norm(l - from) * Len(link);
        if (Vec3 d{l.x - hips.x, l.y - hips.y, 0}; Len(d) < 14 && l.z < hips.z + 60) {
            d = Norm(d) * 14;
            l.x = hips.x + d.x;
            l.y = hips.y + d.y;
        }  // keep out of the body
        x = root + Rot(rootRot, l);
        q_[par] = Between(Rot(q_[par], link), l - from) * q_[par];
        p_[b] = l;
        q_[b] = q_[par];
    }

    Frames rest_;
    double lift_ = 0;
    std::vector<Quat> q_;
    std::vector<Vec3> p_;
    std::vector<Info> kind_;
    std::vector<Vec3> hair_, hairPrev_;
    std::vector<int> child_;
    Limb limb_[2]{};
    int pelvis_ = -1, chest_ = -1;
    Vec3 lastRoot_{};
    bool started_ = false;
};

// The player's rest pose, for telling "standing straight" from "leaning".
inline const Pose& PlayerRest() {
    static const Pose p{{
        {-5.04, -0.00, 102.61},   // SK_Spine
        {-4.57, -0.00, 147.73},   // SK_Neck
        {-0.27, -0.00, 158.56},   // SK_Head
        {7.26, -2.95, 165.87},    // SK_EyeJoint_L
        {7.26, 2.90, 165.87},     // SK_EyeJoint_R
        {-4.45, -15.96, 143.23},  // SK_L_UpperArm
        {-2.57, -32.36, 119.79},  // SK_L_Forearm
        {7.80, -43.79, 102.69},   // SK_L_Hand
        {10.54, -42.13, 100.71},  // SK_L_Finger0
        {13.04, -41.52, 96.10},   // SK_L_Finger01
        {14.25, -41.50, 92.63},   // SK_L_Finger02
        {14.00, -47.59, 93.61},   // SK_L_Finger11
        {14.84, -48.01, 89.75},   // SK_L_Finger12
        {14.76, -47.70, 87.03},   // SK_L_Finger13
        {11.47, -49.08, 93.49},   // SK_L_Finger21
        {12.13, -49.52, 88.13},   // SK_L_Finger22
        {12.06, -48.85, 85.51},   // SK_L_Finger23
        {8.82, -49.74, 93.29},    // SK_L_Finger31
        {8.91, -50.55, 89.14},    // SK_L_Finger32
        {8.95, -49.91, 86.61},    // SK_L_Finger33
        {6.16, -49.52, 93.24},    // SK_L_Finger41
        {5.86, -50.26, 90.65},    // SK_L_Finger42
        {6.03, -49.89, 88.39},    // SK_L_Finger43
        {-0.00, -9.90, 92.13},    // SK_L_Thigh
        {2.59, -12.56, 50.80},    // SK_L_Calf
        {-3.80, -15.15, 9.87},    // SK_L_Foot
        {12.08, -17.00, 1.30},    // SK_L_Toe0
        {-4.45, 15.96, 143.23},   // SK_R_UpperArm
        {-2.57, 32.36, 119.79},   // SK_R_Forearm
        {7.80, 43.79, 102.69},    // SK_R_Hand
        {10.54, 42.13, 100.71},   // SK_R_Finger0
        {13.04, 41.52, 96.10},    // SK_R_Finger01
        {14.25, 41.50, 92.63},    // SK_R_Finger02
        {14.00, 47.59, 93.61},    // SK_R_Finger11
        {14.84, 48.01, 89.75},    // SK_R_Finger12
        {14.76, 47.70, 87.03},    // SK_R_Finger13
        {11.47, 49.08, 93.49},    // SK_R_Finger21
        {12.13, 49.52, 88.13},    // SK_R_Finger22
        {12.06, 48.85, 85.51},    // SK_R_Finger23
        {8.82, 49.74, 93.29},     // SK_R_Finger31
        {8.91, 50.55, 89.14},     // SK_R_Finger32
        {8.95, 49.91, 86.61},     // SK_R_Finger33
        {6.16, 49.52, 93.24},     // SK_R_Finger41
        {5.86, 50.26, 90.65},     // SK_R_Finger42
        {6.03, 49.89, 88.39},     // SK_R_Finger43
        {0.00, 9.90, 92.13},      // SK_R_Thigh
        {2.59, 12.56, 50.80},     // SK_R_Calf
        {-3.80, 15.15, 9.87},     // SK_R_Foot
        {12.08, 17.00, 1.30},     // SK_R_Toe0
    }};
    return p;
}
}  // namespace rig
