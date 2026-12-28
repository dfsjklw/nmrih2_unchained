// Loads the model, poses it on the player's real skeleton, checks the result and draws pictures of it.
#include "../sdk/overlay.h"
#include "../engine/models/rig.h"
#include "../engine/models/texture.h"
#include <cstdio>
using namespace rig;
static int g_fail;

static void Check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_fail += !ok;
}

static void Paint(const Actor& a, std::vector<uint32_t>& img, std::vector<float>& depth, int W, int H, int left, int w,
                  double yaw) {
    const double c = std::cos(yaw), s = std::sin(yaw), z = H / 200.0;
    std::vector<Vec3> P, N;
    for (auto& sec : a.model.sections) {
        a.Skin(sec, P, N);
        for (size_t t = 0; t < sec.tris.size(); t += 3) {
            Vec3 v[3], n{};
            for (int k = 0; k < 3; ++k) {
                const Vec3 p = P[sec.tris[t + k]], m = N[sec.tris[t + k]];
                v[k] = {left + w / 2 + (p.y * c - p.x * s) * -z * -1, H - 12 - p.z * z, p.x * c + p.y * s};
                n = n + m;
            }
            for (auto& q : v) q.x = 2 * (left + w / 2) - q.x;  // seen from the front
            n = Norm(n);
            if (n.x * c + n.y * s <= 0) continue;
            const double area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
            if (std::abs(area) < 1e-9) continue;
            const float light = float(0.45 + 0.55 * std::max(0.0, Dot(n, Norm({c - s * 0.5, s + c * 0.5, 0.6}))));
            uint32_t col = 0xff000000;
            for (int k = 0; k < 3; ++k)
                col |= uint32_t(255 * std::pow(std::min(1.f, sec.color[k] * light), 1 / 2.2f)) << (16 - 8 * k);
            const int x0 = std::max(left, int(std::min({v[0].x, v[1].x, v[2].x}))),
                      x1 = std::min(left + w - 1, int(std::max({v[0].x, v[1].x, v[2].x})) + 1);
            const int y0 = std::max(0, int(std::min({v[0].y, v[1].y, v[2].y}))),
                      y1 = std::min(H - 1, int(std::max({v[0].y, v[1].y, v[2].y})) + 1);
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const double b1 = ((x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (y - v[0].y)) / area,
                                 b2 = ((v[1].x - v[0].x) * (y - v[0].y) - (x - v[0].x) * (v[1].y - v[0].y)) / area;
                    if (b1 < 0 || b2 < 0 || b1 + b2 > 1) continue;
                    const float d = float(v[0].z + (v[1].z - v[0].z) * b1 + (v[2].z - v[0].z) * b2);
                    if (d > depth[size_t(y) * W + x]) {
                        depth[size_t(y) * W + x] = d;
                        img[size_t(y) * W + x] = col;
                    }
                }
        }
    }
}

// Turns a joint and everything beyond it, as an animation would.
static void Turn(Pose& p, int joint, std::initializer_list<int> also, Vec3 axis, double deg) {
    const double h = deg * 3.14159265 / 360;
    axis = Norm(axis);
    const Quat q{axis.x * std::sin(h), axis.y * std::sin(h), axis.z * std::sin(h), std::cos(h)};
    const Vec3 o = p[joint];
    for (int j : also) p[j] = o + Rot(q, p[j] - o);
}

int wmain(int, wchar_t** argv) {
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
    const std::wstring dir = argv[1], file = dir + L"\\miku_v2.pmd";
    std::string err;
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) {
        printf("model: skipped, the model has not been downloaded\n");
        return 0;
    }
    auto m = LoadPmd(file, TextureSampler(dir), err);
    if (!m) {
        printf("FAIL load: %s\n", err.c_str());
        return 1;
    }
    size_t nv = 0, nt = 0;
    for (auto& s : m->sections) nv += s.verts.size(), nt += s.tris.size() / 3;
    printf("     %zu sections, %zu vertices, %zu triangles, %zu bones\n", m->sections.size(), nv, nt, m->bones.size());
    Check(m->sections.size() < 40 && nv < 80000, "small enough to update every frame");

    // Damaged files must fail cleanly.
    std::ifstream f(file, std::ios::binary);
    const std::string whole((std::istreambuf_iterator<char>(f)), {});
    int survived = 0;
    for (size_t cut : {size_t(0), size_t(100), size_t(290), size_t(5000), whole.size() / 3, whole.size() / 2,
                       whole.size() * 3 / 4}) {
        const std::wstring t = std::wstring(argv[2]) + L".broken";
        {
            std::ofstream o(t, std::ios::binary);
            o.write(whole.data(), cut);
        }
        survived += !LoadPmd(t, {}, err);
        DeleteFileW(t.c_str());
    }
    Check(survived == 7, "damaged models are refused");

    {
        Model alone = *m;
        alone.order.push_back(int(alone.bones.size()));
        alone.bones.push_back({L"左髪９", -1, {}});
        Actor a(std::move(alone), PlayerRest());
        a.Update(PlayerRest(), {}, {}, 0.016);
        Check(true, "a hair bone that hangs on nothing");
    }

    {  // Any script mod can bring a model, so a hostile one must do no harm either.
        const std::wstring t = std::wstring(argv[2]) + L".hostile";
        uint32_t seed = 12345;
        auto rnd = [&] {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return seed;
        };
        int loaded = 0, refused = 0;
        const auto t0 = GetTickCount64();
        const size_t vertices = 283 + 4 + size_t(*reinterpret_cast<const uint32_t*>(whole.data() + 283)) * 38;
        for (int i = 0; i < 400 && GetTickCount64() - t0 < 25000; ++i) {
            std::string d = whole;
            const int n = 1 + rnd() % 12;
            for (int k = 0; k < n; ++k) {
                const size_t at = i % 2 ? 283 + rnd() % (d.size() - 283) : vertices + rnd() % (d.size() - vertices);
                d[at] = char(rnd() % 3 ? rnd() : 0xff);
            }
            {
                std::ofstream o(t, std::ios::binary);
                o.write(d.data(), std::streamsize(d.size()));
            }
            if (auto x = LoadPmd(t, {}, err)) {
                ++loaded;
                Actor b(std::move(*x), PlayerRest());
                b.Update(PlayerRest(), {}, {}, 0.016);
                std::vector<Vec3> p, q;
                for (auto& s : b.model.sections) b.Skin(s, p, q);
            } else
                ++refused;
        }
        DeleteFileW(t.c_str());
        printf("     %d damaged models loaded, %d refused\n", loaded, refused);
        Check(loaded + refused >= 100, "randomly damaged models do no harm");
    }
    const Pose rest = PlayerRest();
    Actor a(std::move(*m), rest);
    a.Update(rest, {}, {}, 0.016);
    std::vector<Vec3> P, N;
    double lo = 1e9, hi = -1e9;
    for (auto& s : a.model.sections) {
        a.Skin(s, P, N);
        for (auto& p : P) lo = std::min(lo, p.z), hi = std::max(hi, p.z);
    }
    printf("     stands from %.1f to %.1f cm, %.2f cm per unit\n", lo, hi, a.scale);
    Check(std::abs(lo) < 4 && hi > 165 && hi < 190, "feet on the ground, human height");
    Check(Len(a.BonePos(L"左手首") - rest[Hand]) < 12 && Len(a.BonePos(L"右手首") - rest[Hand + Side]) < 12,
          "hands are where the player's hands are");
    Check(a.BonePos(L"左足").y < 0 && a.BonePos(L"右足").y > 0, "left is left");

    // Crouching and aiming two-handed, looking left.
    Pose aim = rest;
    const Vec3 y{0, 1, 0}, zax{0, 0, 1};
    for (int s = 0; s < 2; ++s) {
        const int j = s * Side;
        Turn(aim, Thigh + j, {Calf + j, Foot + j, Toe + j}, y, s ? -75 : -20);
        Turn(aim, Calf + j, {Foot + j, Toe + j}, y, s ? 95 : 70);
        const auto hand = {Hand + j, Th0 + j, Th1 + j, Th2 + j, In1 + j, In2 + j, In3 + j, Mi1 + j,
                           Mi2 + j,  Mi3 + j, Ri1 + j, Ri2 + j, Ri3 + j, Li1 + j, Li2 + j, Li3 + j};
        std::vector<int> all(hand);
        const Vec3 sh = aim[Arm + j], target{sh.x + 42, s ? 6. : -4., sh.z - 4},
                   el{sh.x + 20, sh.y + (s ? 8 : -8), sh.z - 18};
        const Vec3 oldF = aim[Fore + j], oldH = aim[Hand + j];
        const Quat q1 = Between(oldF - sh, el - sh), q2 = Between(Rot(q1, oldH - oldF), target - el) * q1;
        aim[Fore + j] = sh + Rot(q1, oldF - sh);
        const Vec3 nf = aim[Fore + j];
        for (int k : all) aim[k] = nf + Rot(q2, aim[k] - oldF);
    }
    Turn(aim, Head, {EyeL, EyeR}, zax, -45);
    double low = 1e9;
    for (int j : {int(Toe), int(Toe + Side)}) low = std::min(low, aim[j].z);
    for (auto& p : aim) p.z -= low - 1.3;
    Actor b(a.model, rest);
    for (int i = 0; i < 60; ++i) b.Update(aim, {}, {}, 0.016);
    Check(Len(b.BonePos(L"左手首") - aim[Hand]) < 12 && Len(b.BonePos(L"右手首") - aim[Hand + Side]) < 12,
          "hands follow an aiming pose");
    Check(Len(b.BonePos(L"左足首") - aim[Foot]) < 5, "feet follow a crouch");

    {
        Actor r(a.model, rest);
        for (int i = 0; i < 300; ++i) r.Update(rest, {}, {}, 0.016);
        const Vec3 t = r.BonePos(L"左髪６"), own = r.model.bones[r.model.Find(L"左髪６")].rest * r.scale;
        Check(Len(t - own) < 8, "twin tails keep their shape when standing");
    }
    // Bhopping forward: the twin tails trail behind and settle again.
    Actor h(a.model, rest);
    Vec3 pos{};
    for (int i = 0; i < 90; ++i) {
        pos.x += 1100 * 0.016;
        h.Update(rest, pos, {}, 0.016);
    }
    const Vec3 fast = h.BonePos(L"左髪６"), still = a.BonePos(L"左髪６");
    printf("     twin tail tip: x %.0f still, %.0f moving\n", still.x, fast.x);
    Check(fast.x < still.x - 30, "twin tails trail when moving");
    bool finite = true;
    for (int i = 0; i < 400; ++i)
        h.Update(i % 7 ? rest : aim, {pos.x + (i == 200 ? 90000 : 0), 0, 0}, {}, i % 5 ? 0.016 : 0.5);
    for (auto& s : h.model.sections) {
        h.Skin(s, P, N);
        for (auto& p : P) finite &= std::isfinite(p.x + p.y + p.z) && Len(p) < 1000;
    }
    Check(finite, "stays in one piece through teleports and stutters");
    LARGE_INTEGER t0, t1, fr;
    QueryPerformanceFrequency(&fr);
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < 50; ++i) {
        a.Update(rest, {}, {}, 0.016);
        for (auto& s : a.model.sections) a.Skin(s, P, N);
    }
    QueryPerformanceCounter(&t1);
    const double ms = (t1.QuadPart - t0.QuadPart) * 1000.0 / fr.QuadPart / 50;
    printf("     %.2f ms per frame\n", ms);
    Check(ms < 6, "fast enough");

    const int W = 1700, H = 760;
    std::vector<uint32_t> img(size_t(W) * H, 0xff5c6460);
    std::vector<float> dep(img.size(), -1e9f);
    a.Update(rest, {}, {}, 0.016);
    Actor run(a.model, rest);
    pos = {};
    for (int i = 0; i < 90; ++i) {
        pos.x += 1100 * 0.016;
        run.Update(rest, pos, {}, 0.016);
    }
    Paint(a, img, dep, W, H, 0, 425, 0);
    Paint(a, img, dep, W, H, 425, 425, 2.6);
    Paint(b, img, dep, W, H, 850, 425, 0.7);
    Paint(run, img, dep, W, H, 1275, 425, 1.3);
    Gdiplus::Bitmap out(W, H, W * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(img.data()));
    CLSID png;
    CLSIDFromString(L"{557cf406-1a04-11d3-9a73-0000f81ef32e}", &png);
    out.Save(argv[2], &png);
    printf("model: %d failures\n", g_fail);
    return g_fail != 0;
}
