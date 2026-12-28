// Mods straight from the host's PC to the joining player. They travel over the info port, so through Steam wherever the
// game does. The hash of a mod's file list identifies it. The player agrees to that list before the transfer starts,
// and we check every file against it. Both sides handle scripts and assets only and refuse programs. The joining side
// asks for small pieces and slows down as soon as they queue up, which leaves the host's connection free for the game.
#pragma once
#include "net.h"
#include <compressapi.h>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#pragma comment(lib, "cabinet.lib")

namespace share {
namespace fs = std::filesystem;
using namespace net;
constexpr uint32_t kPiece = 32 * 1024, kList = 0xffffffff;
constexpr uint64_t kMostBytes = 512ull << 20;
constexpr size_t kMostFiles = 5000, kMostList = 1 << 20;

struct File {
    std::string path, hash;
    uint64_t size = 0;
};

struct Package {
    fs::path dir;
    std::string hash, list;
    std::vector<File> files;
    uint64_t bytes = 0;
};

// ---- what a mod is made of -----------------------------------------------------------------------
inline fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

inline std::string ToUtf8(const fs::path& p) {
    const auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

inline std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}

struct Sha {
    BCRYPT_HASH_HANDLE h = nullptr;

    Sha() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0); }

    ~Sha() {
        if (h) BCryptDestroyHash(h);
    }

    Sha(const Sha&) = delete;
    Sha& operator=(const Sha&) = delete;

    void Add(const void* p, size_t n) { BCryptHashData(h, PUCHAR(p), ULONG(n), 0); }

    std::string End() {
        uint8_t o[32]{};
        return h && BCryptFinishHash(h, o, 32, 0) >= 0 ? Hex(o, 32) : "";
    }
};

inline std::string HashOf(const std::string& s) {
    Sha h;
    h.Add(s.data(), s.size());
    return h.End();
}

inline std::string HashOf(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    Sha h;
    std::vector<char> b(1 << 20);
    while (f) {
        f.read(b.data(), std::streamsize(b.size()));
        if (f.gcount() > 0) h.Add(b.data(), size_t(f.gcount()));
    }
    return f.bad() ? "" : h.End();
}

inline bool GoodHash(const std::string& s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// A path that stays inside the mod's folder on any Windows, and a kind of file mods may have. Leaves out what the
// player's own copy keeps there.
inline bool GoodPath(const std::string& p) {
    if (p.empty() || p.size() > 180) return false;
    const std::string l = Lower(p);
    if (l == "config.ini" || l.starts_with("data/") || l == "data") return false;
    size_t at = 0, depth = 0;
    while (at <= l.size()) {
        size_t e = l.find('/', at);
        if (e == std::string::npos) e = l.size();
        const std::string part = l.substr(at, e - at);
        at = e + 1;
        if (part.empty() || part.front() == ' ' || part.front() == '.' || part.back() == ' ' || part.back() == '.' ||
            ++depth > 8)
            return false;
        for (char c : part)
            if (uint8_t(c) < 32 || strchr("<>:\"|?*\\", c)) return false;
        const std::string stem = part.substr(0, part.find('.'));
        for (auto* bad : {"con", "prn", "aux", "nul", "conin$", "conout$"})
            if (stem == bad) return false;
        if (stem.size() >= 4 && (stem.starts_with("com") || stem.starts_with("lpt"))) {
            const std::string n = stem.substr(3);
            if ((n.size() == 1 && n[0] >= '0' && n[0] <= '9') || uint8_t(n[0]) >= 128) return false;
        }
    }
    const size_t dot = l.rfind('.');
    const std::string name = l.substr(l.rfind('/') + 1),
                      ext = dot == std::string::npos || dot < l.size() - name.size() ? "" : l.substr(dot);
    if (ext.empty()) return name == "license" || name == "readme";
    for (auto* ok : {".ini", ".luau", ".txt", ".md",  ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".wav", ".mp3", ".ogg",
                     ".pmd", ".spa",  ".sph", ".bsp", ".nmo", ".vtf", ".vmt",  ".mdl", ".vvd", ".vtx", ".phy"})
        if (ext == ok) return true;
    return false;
}

inline std::string Listing(const std::vector<File>& files) {
    std::string s;
    for (auto& f : files) s += f.hash + " " + std::to_string(f.size) + " " + f.path + "\n";
    return s;
}

// Reads a list from a stranger.
inline bool ReadList(const std::string& s, std::vector<File>& files, uint64_t& bytes) {
    files.clear();
    bytes = 0;
    std::set<std::string> names;
    if (s.empty() || s.size() > kMostList || s.back() != '\n') return false;
    size_t at = 0;
    while (at < s.size()) {
        const size_t e = s.find('\n', at);
        const std::string l = s.substr(at, e - at);
        at = e + 1;
        const size_t b = l.find(' ', 65);
        if (l.size() < 68 || l[64] != ' ' || b == std::string::npos || b - 65 > 10 || b == 65) return false;
        File f{l.substr(b + 1), l.substr(0, 64)};
        const std::string n = l.substr(65, b - 65);
        if (n.find_first_not_of("0123456789") != std::string::npos) return false;
        f.size = strtoull(n.c_str(), nullptr, 10);
        if (!GoodHash(f.hash) || !GoodPath(f.path) || !names.insert(Lower(f.path)).second ||
            files.size() >= kMostFiles || (bytes += f.size) > kMostBytes)
            return false;
        files.push_back(std::move(f));
    }
    return names.count("mod.ini") != 0;
}

// The files of a mod on this PC. Empty when we cannot send it. Reads only changed files again.
inline std::shared_ptr<Package> Scan(const fs::path& dir) {
    struct Seen {
        uint64_t size;
        fs::file_time_type at;
        std::string hash;
    };

    static std::mutex lock;
    static std::map<std::wstring, Seen> seen;
    std::lock_guard l(lock);
    auto p = std::make_shared<Package>();
    p->dir = dir;
    std::error_code e;
    std::vector<fs::path> all;
    for (fs::recursive_directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) {
        std::error_code x;
        const DWORD a = GetFileAttributesW(i->path().c_str());
        if (a == INVALID_FILE_ATTRIBUTES || a & FILE_ATTRIBUTE_REPARSE_POINT) {
            i.disable_recursion_pending();
            continue;
        }
        if (i->is_regular_file(x)) {
            if (!_wcsicmp(i->path().extension().c_str(), L".dll")) return nullptr;
            all.push_back(i->path());
        }
    }
    if (e) return nullptr;
    for (auto& f : all) {
        File x;
        x.path = ToUtf8(f.lexically_relative(dir));
        if (!GoodPath(x.path)) continue;
        std::error_code c;
        x.size = fs::file_size(f, c);
        const auto at = fs::last_write_time(f, c);
        if (c || (p->bytes += x.size) > kMostBytes || p->files.size() >= kMostFiles) return nullptr;
        auto& s = seen[f.wstring()];
        if (s.hash.empty() || s.size != x.size || s.at != at) s = {x.size, at, HashOf(f)};
        x.hash = s.hash;
        if (x.hash.empty()) return nullptr;
        p->files.push_back(std::move(x));
    }
    std::sort(p->files.begin(), p->files.end(), [](auto& a, auto& b) { return a.path < b.path; });
    p->list = Listing(p->files);
    std::vector<File> back;
    uint64_t n;
    if (!ReadList(p->list, back, n)) return nullptr;
    p->hash = HashOf(p->list);
    return p;
}

// ---- pieces --------------------------------------------------------------------------------------
struct Head {
    uint32_t file, piece, raw, packed;
};  // packed == raw: stored without compression

struct Packer {
    COMPRESSOR_HANDLE c = nullptr;
    DECOMPRESSOR_HANDLE d = nullptr;

    ~Packer() {
        if (c) CloseCompressor(c);
        if (d) CloseDecompressor(d);
    }

    std::string Pack(const std::string& in) {
        if (!c && !CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF | COMPRESS_RAW, nullptr, &c)) return in;
        std::string out(in.size(), 0);
        SIZE_T n = 0;
        if (in.size() < 256 || !Compress(c, in.data(), in.size(), out.data(), out.size(), &n) || n + 64 >= in.size())
            return in;
        out.resize(n);
        return out;
    }

    bool Open(const char* in, size_t n, std::string& out) {
        if (n == out.size()) {
            memcpy(out.data(), in, n);
            return true;
        }
        if (!d && !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF | COMPRESS_RAW, nullptr, &d)) return false;
        SIZE_T got = 0;
        return Decompress(d, in, n, out.data(), out.size(), &got) && got == out.size();
    }
};

inline uint32_t PieceSize(uint64_t size, uint32_t piece) {
    const uint64_t at = uint64_t(piece) * kPiece;
    return at >= size ? 0 : uint32_t(std::min<uint64_t>(kPiece, size - at));
}

// Like net's Transfer, with two differences: it stops at once when told to, and it gives up only after a while without
// progress.
inline bool Move(SOCKET s, char* p, size_t n, bool write, const std::function<bool()>& stop, ULONGLONG idle) {
    ULONGLONG last = GetTickCount64();
    while (n) {
        if (stop()) return false;
        if (!Wait(s, write, GetTickCount64() + 100)) {
            if (GetTickCount64() - last > idle) return false;
            continue;
        }
        const int k =
            write ? send(s, p, int(std::min<size_t>(n, 1 << 20)), 0) : recv(s, p, int(std::min<size_t>(n, 1 << 20)), 0);
        if (k <= 0) {
            if (k < 0 && WSAGetLastError() == WSAEWOULDBLOCK) continue;
            return false;
        }
        last = GetTickCount64();
        p += k;
        n -= size_t(k);
    }
    return true;
}

inline void Quick(SOCKET s) {
    BOOL on = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&on), sizeof on);
}

// ---- the host ------------------------------------------------------------------------------------
class Host {
public:
    std::atomic<int> players{16};  // players served at a time, the others wait
    std::atomic<int> limit{0};     // bytes a second for everybody together, 0 for none
    std::atomic<uint64_t> sent{0};

    void Offer(std::vector<std::shared_ptr<Package>> p) {
        std::lock_guard l(m_);
        offered_.clear();
        for (auto& x : p)
            if (x) offered_[x->hash] = x;
    }

    int Busy() const { return busy_; }

    // One connection, after the password check. Runs on its thread until the other side has enough.
    void Serve(SOCKET s, const std::string& hash, const std::function<bool()>& stop) {
        std::shared_ptr<Package> p;
        {
            std::lock_guard l(m_);
            const auto i = offered_.find(hash);
            if (i != offered_.end()) p = i->second;
        }
        const ULONGLONG until = GetTickCount64() + 3000;
        if (!p) {
            Send(s, {{"no", "The server's mods changed, retry"}}, until);
            return;
        }

        struct Slot {
            std::atomic<int>& n;
            bool ok;

            Slot(std::atomic<int>& x, int top) : n(x), ok(++x <= top) {}

            ~Slot() { --n; }
        } slot(busy_, players);

        if (!slot.ok) {
            Send(s, {{"wait", ""}}, until);
            return;
        }
        if (!Send(s, {{"ok", std::to_string(p->list.size())}}, until)) return;
        Quick(s);
        Packer pack;
        std::ifstream f;
        uint32_t open = kList;
        // Whoever asks for nothing has to go, as others wait for the place. After the list a player's PC looks for what
        // it has already, which takes a while.
        int64_t patience = 90000;
        bool listed = true;
        for (;;) {
            uint32_t ask[2];
            const ULONGLONG since = GetTickCount64();
            if (!Move(s, reinterpret_cast<char*>(ask), sizeof ask, false, stop,
                      std::min<ULONGLONG>(listed ? 60000 : 15000, ULONGLONG(patience))))
                return;
            patience = std::min<int64_t>(patience - int64_t(GetTickCount64() - since) + 500, 90000);
            if (patience <= 0) return;
            listed = ask[0] == kList;
            std::string raw;
            const bool list = ask[0] == kList;
            if (!list && ask[0] >= p->files.size()) return;
            const uint32_t n = PieceSize(list ? p->list.size() : p->files[ask[0]].size, ask[1]);
            if (!n) return;
            const uint64_t at = uint64_t(ask[1]) * kPiece;
            if (list)
                raw = p->list.substr(size_t(at), n);
            else {
                if (open != ask[0]) {
                    f.close();
                    f.clear();
                    f.open(p->dir / FromUtf8(p->files[ask[0]].path), std::ios::binary);
                    open = ask[0];
                }
                raw.resize(n);
                f.seekg(std::streamoff(at));
                if (!f.read(raw.data(), n)) return;
            }
            const std::string body = pack.Pack(raw);
            const Head h{ask[0], ask[1], n, uint32_t(body.size())};
            std::string out(reinterpret_cast<const char*>(&h), sizeof h);
            out += body;
            if (!Allow(out.size(), stop) || !Move(s, out.data(), out.size(), true, stop, 30000)) return;
            sent += out.size();
        }
    }

private:
    std::mutex m_;
    std::map<std::string, std::shared_ptr<Package>> offered_;
    std::atomic<int> busy_{0};
    std::mutex pace_;
    double next_ = 0;

    bool Allow(size_t n, const std::function<bool()>& stop) {
        const int most = limit;
        if (most <= 0) return true;
        double at;
        {
            std::lock_guard l(pace_);
            const double now = double(GetTickCount64());
            at = std::max(next_, now);
            next_ = at + double(n) * 1000 / most;
        }
        while (double(GetTickCount64()) < at) {
            if (stop()) return false;
            Sleep(DWORD(std::clamp(at - double(GetTickCount64()), 1.0, 100.0)));
        }
        return true;
    }
};

// ---- whoever joins -------------------------------------------------------------------------------
struct Progress {
    std::atomic<bool> cancel{false};
    std::atomic<uint64_t> done{0}, total{0}, wire{0};
    std::atomic<bool> waiting{false};
};  // wire: bytes that crossed the network

inline fs::path Folder(const fs::path& root, const std::string& id, const std::string& hash) {
    return root / L"synced" / id / hash.substr(0, 16);
}

// Downloaded before and still what it was.
inline std::shared_ptr<Package> Have(const fs::path& root, const std::string& id, const std::string& hash) {
    if (!GoodId(id) || !GoodHash(hash)) return nullptr;
    const fs::path d = Folder(root, id, hash);
    std::error_code e;
    if (!fs::exists(d / L"mod.ini", e)) return nullptr;
    auto p = Scan(d);
    return p && p->hash == hash ? p : nullptr;
}

struct Pace {  // how much may be on its way: more while pieces come back at once, less when they queue up somewhere
    double size = 4 * kPiece, best = 1e9, low = 1e9, came = 0, last[8]{};
    size_t n = 0;
    ULONGLONG until = 0;

    void Came(
        uint32_t raw,
        double ms) {  // judged once per round by its quickest piece: a lost packet holds up a few, a queue holds up all
        best = std::min(best, ms);
        low = std::min(low, ms);
        last[n++ % 8] = ms;
        came += raw;
        const ULONGLONG now = GetTickCount64();
        if (now < until) return;
        const double queue = low - best;
        if (queue > 90)
            size *= std::max(0.5, (best + 60) / low);
        else if (const double newest = *std::min_element(last, last + std::min<size_t>(n, 8)) - best; newest < 60)
            size += std::min(came, size) * (60 - newest) / 60;
        size = std::clamp<double>(size, 2 * kPiece, 8 << 20);
        low = 1e9;
        came = 0;
        until = now + ULONGLONG(ms);
    }
};

// Fetches one mod into its folder. What arrived stays there for the next try. Blocks. Returns the reason it failed;
// "wait" when the host is busy with others.
class Taker {
public:
    Pace pace;
    bool got = false;  // got: something new arrived

    std::string Take(const std::string& ip, int port, const std::string& password, const ModInfo& m,
                     const fs::path& root, const std::vector<fs::path>& reuse, Progress& now) {
        Client c;
        Info i;
        std::string error;
        const auto stop = [&] { return bool(now.cancel); };
        if (!GoodId(m.id) || !GoodHash(m.hash)) return "The server sent something unreadable";
        if (!c.Ask(ip, port, i, error)) return error;
        Rows r;
        const SOCKET s = c.Raw();
        const ULONGLONG until = GetTickCount64() + 5000;
        if (!c.Tell({{"fetch", i.password ? Proof(i.nonce, password) : "", m.hash}}, until) ||
            !Receive(s, r, until, 4096) || r.empty() || r[0].size() < 2)
            return Lost;
        if (r[0][0] == "wait") return "wait";
        if (r[0][0] != "ok") {
            error = Clean(r[0][1], 200);
            return error.empty() ? "The server refused" : error;
        }
        Quick(s);
        const uint64_t size = strtoull(r[0][1].c_str(), nullptr, 10);
        if (!size || size > kMostList) return Bad;
        std::string list;
        std::vector<Part> want;
        for (uint32_t k = 0; PieceSize(size, k); ++k) want.push_back({kList, k, PieceSize(size, k)});
        if (auto e = Pull(s, want, now, stop,
                          [&](const Part&, const std::string& d) {
                              list += d;
                              return true;
                          });
            !e.empty())
            return e;
        std::vector<File> files;
        uint64_t bytes;
        if (HashOf(list) != m.hash || !ReadList(list, files, bytes) || bytes != m.size) return Bad;
        const fs::path to = Folder(root, m.id, m.hash), part = to.wstring() + L".part";
        const uint64_t before = now.done;
        try {
            fs::create_directories(part);
            want.clear();
            std::vector<bool> ready(files.size(), false);
            std::vector<uint32_t> empty;
            for (uint32_t k = 0; k < files.size(); ++k) {
                const File& f = files[k];
                const fs::path at = part / FromUtf8(f.path), half = at.wstring() + L".~";
                fs::create_directories(at.parent_path());
                std::error_code e;
                if (now.cancel) return "cancelled";
                if (fs::file_size(at, e) == f.size && !e && HashOf(at) == f.hash)
                    ready[k] = true;
                else {
                    fs::remove(at, e);
                    for (auto& d : reuse)
                        if (!ready[k]) {
                            const fs::path old = d / FromUtf8(f.path);
                            if (fs::file_size(old, e) == f.size && !e && HashOf(old) == f.hash) {
                                fs::copy_file(old, at);
                                ready[k] = HashOf(at) == f.hash;
                            }
                        }
                }
                if (ready[k]) {
                    now.done += f.size;
                    continue;
                }
                uint64_t n = fs::file_size(half, e);
                if (e) n = 0;
                n = n > f.size ? 0 : n / kPiece * kPiece;
                if (n == f.size && n) n -= kPiece;
                {
                    std::ofstream make(half, std::ios::binary | std::ios::app);
                    if (!make) return Disk;
                }
                fs::resize_file(half, n);
                now.done += n;
                if (!f.size) empty.push_back(k);
                for (uint32_t q = uint32_t(n / kPiece); PieceSize(f.size, q); ++q)
                    want.push_back({k, q, PieceSize(f.size, q)});
            }
            std::ofstream out;
            uint32_t open = kList;
            std::string why;
            auto finish = [&](uint32_t k) {
                const fs::path at = part / FromUtf8(files[k].path), half = at.wstring() + L".~";
                if (HashOf(half) != files[k].hash) {
                    std::error_code e;
                    fs::remove(half, e);
                    why = Bad;
                    return false;
                }
                fs::rename(half, at);
                return true;
            };
            for (uint32_t k : empty)
                if (!finish(k)) return why;
            const auto e = Pull(s, want, now, stop, [&](const Part& p, const std::string& d) {
                if (open != p.file) {
                    out.close();
                    out.clear();
                    out.open(part / (FromUtf8(files[p.file].path).wstring() + L".~"), std::ios::binary | std::ios::app);
                    open = p.file;
                }
                if (!out.write(d.data(), std::streamsize(d.size()))) {
                    why = Disk;
                    return false;
                }
                got = true;
                now.done += d.size();
                if (uint64_t(p.piece) * kPiece + d.size() == files[p.file].size) {
                    out.close();
                    open = kList;
                    if (!out) {
                        why = Disk;
                        return false;
                    }
                    return finish(p.file);
                }
                return true;
            });
            out.close();
            if (!why.empty() || !e.empty()) {
                now.done = before;
                return why.empty() ? e : why;
            }
            std::error_code gone;
            fs::remove_all(to, gone);
            fs::rename(part, to);
            if (!Have(root, m.id, m.hash)) {
                fs::remove_all(to, gone);
                now.done = before;
                return Bad;
            }
            return {};
        } catch (const std::exception&) {
            now.done = before;
            return Disk;
        }
    }

    static inline const std::string Lost = "The connection was lost", Bad = "The download was damaged",
                                    Disk = "Could not write files";

private:
    struct Part {
        uint32_t file, piece, size;
    };

    Packer pack_;

    std::string Pull(SOCKET s, const std::vector<Part>& want, Progress& now, const std::function<bool()>& stop,
                     const std::function<bool(const Part&, const std::string&)>& take) {
        size_t next = 0;
        uint64_t out = 0;
        std::deque<std::pair<size_t, LARGE_INTEGER>> on;
        LARGE_INTEGER hz, t;
        QueryPerformanceFrequency(&hz);
        std::string raw, body;
        while (next < want.size() || !on.empty()) {
            std::string ask;
            while (next < want.size() && on.size() < 512 &&
                   (on.empty() || double(out + want[next].size) <= pace.size)) {
                const uint32_t q[2]{want[next].file, want[next].piece};
                ask.append(reinterpret_cast<const char*>(q), sizeof q);
                QueryPerformanceCounter(&t);
                on.push_back({next, t});
                out += want[next++].size;
            }
            if (!ask.empty() && !Move(s, ask.data(), ask.size(), true, stop, 20000))
                return now.cancel ? "cancelled" : Lost;
            Head h;
            if (!Move(s, reinterpret_cast<char*>(&h), sizeof h, false, stop, 20000))
                return now.cancel ? "cancelled" : Lost;
            const Part& p = want[on.front().first];
            if (h.file != p.file || h.piece != p.piece || h.raw != p.size || !h.packed || h.packed > h.raw) return Bad;
            body.resize(h.packed);
            if (!Move(s, body.data(), body.size(), false, stop, 20000)) return now.cancel ? "cancelled" : Lost;
            QueryPerformanceCounter(&t);
            pace.Came(h.raw, double(t.QuadPart - on.front().second.QuadPart) * 1000 / double(hz.QuadPart));
            on.pop_front();
            out -= p.size;
            now.wire += sizeof h + h.packed;
            raw.assign(p.size, 0);
            if (!pack_.Open(body.data(), body.size(), raw)) return Bad;
            if (!take(p, raw)) return Bad;
        }
        return {};
    }
};

// All of them, trying again when the connection breaks. "where" finds the server again: its address on this PC and
// port. Blocks.
inline std::string TakeAll(const std::vector<ModInfo>& mods, const std::string& password, const fs::path& root,
                           const std::function<std::vector<fs::path>(const std::string&)>& reuse,
                           const std::function<std::string(int&)>& where, Progress& now) {
    Taker t;
    for (auto& m : mods) {
        if (Have(root, m.id, m.hash)) {
            now.done += m.size;
            continue;
        }
        int tries = 0;
        const ULONGLONG since = GetTickCount64();
        for (;;) {
            if (now.cancel) return "cancelled";
            int port = 0;
            const std::string ip = where(port);
            t.got = false;
            std::string e =
                ip.empty() ? "The server does not answer" : t.Take(ip, port, password, m, root, reuse(m.id), now);
            now.waiting = e == "wait";
            if (e.empty()) break;
            if (now.cancel) return "cancelled";
            if (e == "wait") {
                if (GetTickCount64() - since > 600000) return "The server is busy";
                for (int k = 0; k < 20 && !now.cancel; ++k) Sleep(100);
                continue;
            }
            if (t.got) tries = 0;
            if ((e != Taker::Lost && e != "The server does not answer") || ++tries > 4) return e;
            for (int k = 0; k < 10 * tries && !now.cancel; ++k) Sleep(100);
        }
    }
    return {};
}

// Old downloads make room, those used longest ago first. Runs before anything is in use.
inline void Tidy(const fs::path& root, uint64_t most) {
    std::error_code e;

    struct One {
        fs::path at;
        fs::file_time_type used;
        uint64_t size;
    };

    std::vector<One> all;
    uint64_t sum = 0;
    for (fs::directory_iterator i(root / L"synced", e), end; !e && i != end; i.increment(e)) {
        std::error_code x;
        for (fs::directory_iterator k(i->path(), x), stop; !x && k != stop; k.increment(x)) {
            One o{k->path(), k->last_write_time(x), 0};
            std::error_code y;
            for (fs::recursive_directory_iterator f(o.at, y), z; !y && f != z; f.increment(y)) {
                std::error_code w;
                if (f->is_regular_file(w)) o.size += f->file_size(w);
            }
            sum += o.size;
            all.push_back(std::move(o));
        }
    }
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.used < b.used; });
    for (auto& o : all) {
        if (sum <= most) break;
        fs::remove_all(o.at, e);
        sum -= o.size;
    }
}

inline void Used(const fs::path& dir) {
    std::error_code e;
    fs::last_write_time(dir, fs::file_time_type::clock::now(), e);
}
}  // namespace share
