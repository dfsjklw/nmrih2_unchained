// Community servers: what a server tells players before they join, and the one-time pass that lets them in. TCP on the
// same port number as the game's UDP port. This file exchanges text only; share.h sends the scripts and assets of mods
// and refuses programs.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace net {
constexpr int kProtocol = 3, kDiscoveryPort = 27779, kMaxConnections = 32, kMaxPerAddress = 6;
constexpr int kMaxLoads = 32, kMaxLoadsPerAddress = 2;  // downloads, so they cannot keep players from joining
constexpr uint32_t kMaxMessage = 64 * 1024;
constexpr size_t kMaxRows = 600, kMaxFields = 12, kMaxText = 4096, kMaxResponder = 16 * 1024;
using Row = std::vector<std::string>;
using Rows = std::vector<Row>;

struct ModInfo {
    std::string id, name, version, url;
    std::vector<std::pair<std::string, std::string>> settings;
    std::string hash;
    uint64_t size = 0;
};  // hash: of its files, when the host can send them

struct Info {
    std::vector<std::pair<std::string, std::string>> notes; /* texts mods share with everybody who joined */
    std::string name, map, about, build;
    int players = 0, max = 0, round = 0;
    bool password = false, steam = false, open = false;  // open: players may keep their own client mods
    std::vector<ModInfo> mods;
    std::string nonce, key;  // of one connection
    int ping = -1;
};

struct Join {
    std::string steam, name, proof, ticket;
    std::vector<std::pair<std::string, std::string>> mods;
    std::string address;
    std::map<std::string, std::string> hashes;
    std::string responder;  // as text, see backend.h
};

struct Pass {
    std::string token, steam, name, address;
    ULONGLONG until = 0;
    std::string responder;
};

// ---- text --------------------------------------------------------------------------------------
inline std::string Pack(const Rows& rows) {
    std::string r;
    for (auto& row : rows) {
        for (size_t i = 0; i < row.size(); ++i) {
            if (i) r += '\t';
            for (char c : row[i])
                if (c == '\\')
                    r += "\\\\";
                else if (c == '\t')
                    r += "\\t";
                else if (c == '\n')
                    r += "\\n";
                else
                    r += c;
        }
        r += '\n';
    }
    return r;
}

inline bool Unpack(const std::string& s, Rows& rows) {
    rows.clear();
    Row row;
    std::string f;
    if (!s.empty() && s.back() != '\n') return false;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\\') {
            if (++i >= s.size()) return false;
            const char e = s[i];
            if (e != '\\' && e != 't' && e != 'n') return false;
            f += e == 't' ? '\t' : e == 'n' ? '\n' : e;
        } else if (c == '\t' || c == '\n') {
            row.push_back(std::move(f));
            f.clear();
            if (row.size() > kMaxFields) return false;
            if (c == '\n') {
                rows.push_back(std::move(row));
                row.clear();
                if (rows.size() > kMaxRows) return false;
            }
        } else
            f += c;
        if (f.size() > kMaxText) return false;
    }
    return true;
}

// Makes text from a stranger safe to show: valid UTF-8, one line, no control or direction-changing characters.
inline std::string Clean(const std::string& s, size_t most) {
    std::wstring w(s.size() + 1, 0);
    w.resize(size_t(std::max(0, MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())))));
    std::wstring o;
    for (wchar_t c : w) {
        if (c < 32 || (c >= 127 && c < 160) || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) ||
            (c >= 0x2066 && c <= 0x2069) || c == 0xfeff)
            c = L' ';
        if (o.size() < most) o += c;
    }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    if (!o.empty() && o.back() >= 0xd800 && o.back() < 0xdc00) o.pop_back();
    std::string r(o.size() * 3 + 1, 0);
    r.resize(size_t(std::max(
        0, WideCharToMultiByte(CP_UTF8, 0, o.data(), int(o.size()), r.data(), int(r.size()), nullptr, nullptr))));
    return r;
}

inline std::string Hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string r;
    for (size_t i = 0; i < n; ++i) {
        r += d[p[i] >> 4];
        r += d[p[i] & 15];
    }
    return r;
}

inline bool Unhex(const std::string& s, std::vector<uint8_t>& out) {
    out.clear();
    if (s.size() % 2) return false;
    auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < s.size(); i += 2) {
        const int a = v(s[i]), b = v(s[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back(uint8_t(a * 16 + b));
    }
    return true;
}

inline std::string Random() {
    uint8_t b[16];
    if (BCryptGenRandom(nullptr, b, sizeof b, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    return Hex(b, sizeof b);
}

// The password itself stays on this side of the network.
inline std::string Proof(const std::string& nonce, const std::string& password) {
    uint8_t out[32];
    if (BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, PUCHAR(password.data()), ULONG(password.size()), PUCHAR(nonce.data()),
                   ULONG(nonce.size()), out, 32) < 0)
        return {};
    return Hex(out, 32);
}

inline bool Same(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    int d = 0;
    for (size_t i = 0; i < a.size(); ++i) d |= a[i] ^ b[i];
    return d == 0;
}

// ---- sockets -------------------------------------------------------------------------------------
struct Startup {
    Startup() {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
    }
};

inline void Init() { static Startup s; }

struct Socket {
    SOCKET s = INVALID_SOCKET;
    Socket() = default;

    explicit Socket(SOCKET x) : s(x) {}

    ~Socket() { Close(); }

    Socket(Socket&& o) noexcept : s(o.s) { o.s = INVALID_SOCKET; }

    Socket& operator=(Socket&& o) noexcept {
        std::swap(s, o.s);
        return *this;
    }

    void Close() {
        if (s != INVALID_SOCKET) closesocket(s);
        s = INVALID_SOCKET;
    }

    explicit operator bool() const { return s != INVALID_SOCKET; }
};

// Everything has one deadline, so a peer that sends a byte now and then cannot hold a connection open.
inline bool Wait(SOCKET s, bool write, ULONGLONG deadline) {
    const ULONGLONG now = GetTickCount64();
    if (now >= deadline) return false;
    const ULONGLONG left = deadline - now;
    timeval tv{long(left / 1000), long(left % 1000 * 1000)};
    fd_set f, e;
    FD_ZERO(&f);
    FD_SET(s, &f);
    FD_ZERO(&e);
    FD_SET(s, &e);
    return select(0, write ? nullptr : &f, write ? &f : nullptr, &e, &tv) > 0 && FD_ISSET(s, &f);
}

inline bool Transfer(SOCKET s, char* p, size_t n, bool write, ULONGLONG deadline) {
    while (n) {
        if (!Wait(s, write, deadline)) return false;
        const int k = write ? send(s, p, int(n), 0) : recv(s, p, int(n), 0);
        if (k <= 0) {
            if (k < 0 && WSAGetLastError() == WSAEWOULDBLOCK) continue;
            return false;
        }
        p += k;
        n -= size_t(k);
    }
    return true;
}

inline bool Send(SOCKET s, const Rows& rows, ULONGLONG deadline) {
    const std::string body = Pack(rows);
    if (body.size() > kMaxMessage) return false;
    std::string m = "NM2U";
    const uint32_t n = uint32_t(body.size());
    m.append(reinterpret_cast<const char*>(&n), 4);
    m += body;
    return Transfer(s, m.data(), m.size(), true, deadline);
}

inline bool Receive(SOCKET s, Rows& rows, ULONGLONG deadline, uint32_t most = kMaxMessage) {
    char h[8];
    if (!Transfer(s, h, 8, false, deadline) || memcmp(h, "NM2U", 4)) return false;
    uint32_t n;
    memcpy(&n, h + 4, 4);
    if (n > most) return false;
    std::string b(n, 0);
    return Transfer(s, b.data(), n, false, deadline) && Unpack(b, rows);
}

// Tickets, password proofs and passes travel sealed: both sides make a key pair for the connection and agree on a key.
// Whoever listens learns nothing. Somebody who sits in between and changes the messages still can; Steam's network
// rules that out too.
class Seal {
public:
    std::string mine;  // the public half

    Seal() {
        uint8_t b[256];
        ULONG n = 0;
        if (BCryptGenerateKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, &pair_, 256, 0) >= 0 &&
            BCryptFinalizeKeyPair(pair_, 0) >= 0 &&
            BCryptExportKey(pair_, nullptr, BCRYPT_ECCPUBLIC_BLOB, b, sizeof b, &n, 0) >= 0)
            mine = Hex(b, n);
    }

    ~Seal() {
        if (pair_) BCryptDestroyKey(pair_);
        if (key_) BCryptDestroyKey(key_);
    }

    Seal(const Seal&) = delete;
    Seal& operator=(const Seal&) = delete;

    bool Agree(const std::string& theirs) {
        std::vector<uint8_t> b;
        if (mine.empty() || key_ || theirs.size() != mine.size() || !Unhex(theirs, b)) return false;
        BCRYPT_KEY_HANDLE other = nullptr;
        BCRYPT_SECRET_HANDLE secret = nullptr;
        uint8_t k[32];
        ULONG n = 0;
        wchar_t sha[] = BCRYPT_SHA256_ALGORITHM;
        BCryptBuffer how{sizeof sha, KDF_HASH_ALGORITHM, sha};
        BCryptBufferDesc list{BCRYPTBUFFER_VERSION, 1, &how};
        const bool ok = BCryptImportKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &other,
                                            b.data(), ULONG(b.size()), 0) >= 0 &&
                        BCryptSecretAgreement(pair_, other, &secret, 0) >= 0 &&
                        BCryptDeriveKey(secret, BCRYPT_KDF_HASH, &list, k, sizeof k, &n, 0) >= 0 && n == sizeof k &&
                        BCryptGenerateSymmetricKey(BCRYPT_AES_GCM_ALG_HANDLE, &key_, nullptr, 0, k, sizeof k, 0) >= 0;
        if (secret) BCryptDestroySecret(secret);
        if (other) BCryptDestroyKey(other);
        SecureZeroMemory(k, sizeof k);
        return ok;
    }

    // One side writes with server true, the other with false, so no number is used twice with a key.
    bool Write(SOCKET s, const Rows& rows, bool server, ULONGLONG deadline) {
        const std::string body = Pack(rows);
        if (!key_ || body.size() > kMaxMessage - 16) return false;
        std::string m = "NM2S";
        const uint32_t n = uint32_t(body.size() + 16);
        m.append(reinterpret_cast<const char*>(&n), 4);
        m.resize(8 + n);
        Head h(server, out_++, m.data() + 8 + body.size());
        ULONG got = 0;
        return BCryptEncrypt(key_, PUCHAR(body.data()), ULONG(body.size()), &h.info, nullptr, 0, PUCHAR(m.data() + 8),
                             ULONG(body.size()), &got, 0) >= 0 &&
               Transfer(s, m.data(), m.size(), true, deadline);
    }

    bool Read(SOCKET s, Rows& rows, bool server, ULONGLONG deadline, uint32_t most = kMaxMessage) {
        char h[8];
        uint32_t n;
        if (!key_ || !Transfer(s, h, 8, false, deadline) || memcmp(h, "NM2S", 4)) return false;
        memcpy(&n, h + 4, 4);
        if (n < 16 || n > most) return false;
        std::string b(n, 0), out(n - 16, 0);
        if (!Transfer(s, b.data(), n, false, deadline)) return false;
        Head x(server, in_++, b.data() + n - 16);
        ULONG got = 0;
        return BCryptDecrypt(key_, PUCHAR(b.data()), n - 16, &x.info, nullptr, 0, PUCHAR(out.data()), n - 16, &got,
                             0) >= 0 &&
               Unpack(out, rows);
    }

private:
    struct Head {
        uint8_t nonce[12]{};
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;

        Head(bool server, uint32_t count, char* tag) {
            nonce[0] = server;
            memcpy(nonce + 4, &count, 4);
            BCRYPT_INIT_AUTH_MODE_INFO(info);
            info.pbNonce = nonce;
            info.cbNonce = sizeof nonce;
            info.pbTag = PUCHAR(tag);
            info.cbTag = 16;
        }

        Head(const Head&) = delete;
        Head& operator=(const Head&) = delete;
    };

    BCRYPT_KEY_HANDLE pair_ = nullptr, key_ = nullptr;
    uint32_t in_ = 0, out_ = 0;
};

struct Address {
    std::string host;
    int port = 7777;
};

// "1.2.3.4", "1.2.3.4:7777" or "play.example.com:7777". Nothing else gets through, as this ends up in a game address.
inline std::optional<Address> ParseAddress(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    s.erase(0, s.find_first_not_of(' '));
    Address a;
    if (const size_t c = s.find(':'); c != std::string::npos) {
        const std::string p = s.substr(c + 1);
        if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return {};
        a.port = atoi(p.c_str());
        s.resize(c);
    }
    if (s.empty() || s.size() > 253 || a.port < 1 || a.port > 65535 || s[0] == '-' || s[0] == '.') return {};
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-'))
            return {};
    a.host = s;
    return a;
}

inline std::string Resolve(const std::string& host) {
    Init();
    addrinfo hint{}, *r = nullptr;
    hint.ai_family = AF_INET;
    hint.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), nullptr, &hint, &r) || !r) return {};
    char b[64]{};
    inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(r->ai_addr)->sin_addr, b, sizeof b);
    freeaddrinfo(r);
    return b;
}

inline Socket Connect(const std::string& ip, int port, ULONGLONG deadline) {
    Init();
    Socket s(socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(u_short(port));
    if (!s || inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return {};
    u_long nb = 1;
    ioctlsocket(s.s, FIONBIO, &nb);
    connect(s.s, reinterpret_cast<sockaddr*>(&a), sizeof a);
    if (!Wait(s.s, true, deadline)) return {};
    return s;
}

// ---- messages ------------------------------------------------------------------------------------
constexpr size_t kMostNotes = 40;

inline bool GoodNote(const std::string& n) {
    return n.size() > 4 && n.size() <= 40 && n.starts_with("all.") &&
           n.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
}

inline Rows Write(const Info& i) {
    Rows r{{"server", std::to_string(kProtocol), i.name, i.map, std::to_string(i.players), std::to_string(i.max),
            i.password ? "1" : "0", i.steam ? "1" : "0", i.build, i.nonce},
           {"about", i.about},
           {"round", std::to_string(i.round)}};
    if (!i.key.empty()) r.push_back({"key", i.key});
    if (i.open) r.push_back({"open"});
    for (auto& n : i.notes) r.push_back({"note", n.first, n.second});
    for (auto& m : i.mods) {
        r.push_back({"mod", m.id, m.name, m.version, m.url});
        if (!m.hash.empty()) {
            r.back().push_back(m.hash);
            r.back().push_back(std::to_string(m.size));
        }
        for (auto& s : m.settings) r.push_back({"set", s.first, s.second});
    }
    return r;
}

inline bool GoodId(const std::string& s) {
    return !s.empty() && s.size() <= 64 &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == std::string::npos;
}

inline bool Read(const Rows& rows, Info& i, std::string& error) {
    if (rows.empty() || rows[0].size() < 2 || rows[0][0] != "server") {
        error = "This is not an Unchained server";
        return false;
    }
    if (atoi(rows[0][1].c_str()) != kProtocol) {
        error = "The server runs another version of NMRiH2: Unchained";
        return false;
    }
    if (rows[0].size() < 10) {
        error = "The server sent something unreadable";
        return false;
    }
    const Row& s = rows[0];
    i.name = Clean(s[2], 64);
    i.map = Clean(s[3], 64);
    i.players = std::clamp(atoi(s[4].c_str()), 0, 999);
    i.max = std::clamp(atoi(s[5].c_str()), 0, 999);
    i.password = s[6] == "1";
    i.steam = s[7] == "1";
    i.build = Clean(s[8], 32);
    i.nonce = s[9].substr(0, 64);
    if (i.name.empty()) i.name = "Unnamed server";
    for (size_t k = 1; k < rows.size(); ++k) {
        const Row& r = rows[k];
        if (r[0] == "about" && r.size() > 1) i.about = Clean(r[1], 300);
        if (r[0] == "open") i.open = true;
        if (r[0] == "key" && r.size() > 1) i.key = r[1].substr(0, 256);
        if (r[0] == "round" && r.size() > 1)
            i.round = atoi(r[1].c_str());  // counts the maps started
        else if (r[0] == "mod" && r.size() > 4 && GoodId(r[1]) && i.mods.size() < 100) {
            i.mods.push_back(
                {r[1], Clean(r[2], 64), Clean(r[3], 24), r[4].starts_with("https://") ? Clean(r[4], 200) : "", {}});
            if (r.size() > 6 && r[5].size() == 64 && r[5].find_first_not_of("0123456789abcdef") == std::string::npos) {
                i.mods.back().hash = r[5];
                i.mods.back().size = strtoull(r[6].c_str(), nullptr, 10);
            }
        } else if (r[0] == "note" && r.size() > 2 && GoodNote(r[1]) && i.notes.size() < kMostNotes)
            i.notes.push_back({r[1], Clean(r[2], 300)});
        else if (r[0] == "set" && r.size() > 2 && GoodId(r[1]) && !i.mods.empty())
            i.mods.back().settings.push_back({r[1], r[2].substr(0, 32)});
    }
    return true;
}

// ---- server --------------------------------------------------------------------------------------
class Server {
public:
    std::function<Info()> info;
    std::function<bool()> alive;  // no: nobody gets an answer
    std::function<std::string(const Join&)>
        check;  // network threads call these; check returns the reason for a refusal, or ""
    std::function<void(SOCKET, const std::string& hash, const std::string& from, const std::function<bool()>& stop)>
        files;  // sends a mod
    std::function<uint64_t(int)>
        who;  // the Steam account behind a connection from this PC, by its port, if it came through Steam

    ~Server() { Stop(); }

    bool Start(int port, std::string password, bool lan = true) {
        Stop();
        Init();
        password_ = std::move(password);
        listen_ = Socket(socket(AF_INET, SOCK_STREAM, 0));
        BOOL on = TRUE;
        setsockopt(listen_.s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&on), sizeof on);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(u_short(port));
        if (!listen_ || bind(listen_.s, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(listen_.s, 16)) {
            listen_.Close();
            return false;
        }
        stop_ = false;
        port_ = port;
        accept_ = std::thread([this] { Accept(); });
        if (lan) {
            found_ = Socket(socket(AF_INET, SOCK_DGRAM, 0));
            setsockopt(found_.s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&on), sizeof on);
            a.sin_port = htons(kDiscoveryPort);
            if (!bind(found_.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) lan_ = std::thread([this] { Answer(); });
        }
        return true;
    }

    void Stop() {
        stop_ = true;
        {
            std::lock_guard l(lock_);
            for (SOCKET s : live_) shutdown(s, SD_BOTH);
        }
        if (accept_.joinable()) accept_.join();
        if (lan_.joinable()) lan_.join();
        while (open_ + loads_ > 0) Sleep(5);
        listen_.Close();
        found_.Close();
        std::lock_guard l(lock_);
        for (auto& p : passes_) over_.push_back(p.steam);
        passes_.clear();
        wrong_.clear();
    }

    // The players whose pass ended without them, once each.
    std::vector<std::string> Over() {
        std::lock_guard l(lock_);
        std::erase_if(passes_, [&](auto& x) {
            if (GetTickCount64() <= x.until) return false;
            over_.push_back(x.steam);
            return true;
        });
        std::erase_if(over_, [&](auto& id) {
            return std::any_of(passes_.begin(), passes_.end(), [&](auto& p) { return p.steam == id; });
        });
        return std::exchange(over_, {});
    }

    bool Running() const { return !stop_; }

    // A pass works once, for two minutes.
    std::optional<Pass> Use(const std::string& token) {
        std::lock_guard l(lock_);
        for (size_t i = 0; i < passes_.size(); ++i)
            if (Same(passes_[i].token, token)) {
                Pass p = passes_[i];
                passes_.erase(passes_.begin() + ptrdiff_t(i));
                if (GetTickCount64() > p.until) {
                    over_.push_back(p.steam);
                    return {};
                }
                return p;
            }
        return {};
    }

private:
    Socket listen_, found_;
    std::thread accept_, lan_;
    std::atomic<bool> stop_{true};
    std::atomic<int> open_{0}, loads_{0};
    std::string password_;
    int port_ = 0;
    std::mutex lock_;
    std::vector<Pass> passes_;
    std::vector<std::string> over_;
    std::set<SOCKET> live_;  // to end them at once
    std::map<std::string, int> busy_, loading_;
    std::map<std::string, std::pair<int, ULONGLONG>> wrong_;

    void Accept() {
        while (!stop_) {
            if (!Wait(listen_.s, false, GetTickCount64() + 100)) continue;
            sockaddr_in a{};
            int n = sizeof a;
            Socket s(accept(listen_.s, reinterpret_cast<sockaddr*>(&a), &n));
            if (!s) continue;
            char ip[64]{};
            inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip);
            if (const uint64_t id = who && ntohl(a.sin_addr.s_addr) == INADDR_LOOPBACK ? who(ntohs(a.sin_port)) : 0)
                snprintf(ip, sizeof ip, "steam.%llu", id);
            {
                std::lock_guard l(lock_);
                if (open_ >= kMaxConnections || busy_[ip] >= kMaxPerAddress) continue;
                ++busy_[ip];
                live_.insert(s.s);
            }
            ++open_;
            u_long nb = 1;
            ioctlsocket(s.s, FIONBIO, &nb);
            std::thread([this, s = std::move(s), from = std::string(ip)]() mutable {
                bool load = false;
                try {
                    Serve(s.s, from, load);
                } catch (...) {}
                {
                    std::lock_guard l(lock_);
                    live_.erase(s.s);
                    s.Close();
                    auto& busy = load ? loading_ : busy_;
                    if (--busy[from] <= 0) busy.erase(from);
                }
                --(load ? loads_ : open_);
            }).detach();
        }
    }

    // Counts this connection as a download from now on.
    bool Load(const std::string& from) {
        std::lock_guard l(lock_);
        if (loads_ >= kMaxLoads || loading_[from] >= kMaxLoadsPerAddress) return false;
        ++loading_[from];
        ++loads_;
        if (--busy_[from] <= 0) busy_.erase(from);
        --open_;
        return true;
    }

    void Serve(SOCKET s, const std::string& from, bool& load) {
        const ULONGLONG until = GetTickCount64() + 5000;
        Rows r;
        if (alive && !alive()) return;
        if (!Receive(s, r, until, 256) || r.empty() || r[0][0] != "info") return;
        Info i = info();
        i.password = !password_.empty();
        i.nonce = Random();
        Seal seal;
        i.key = seal.mine;
        if (i.nonce.empty() || i.key.empty() || !Send(s, Write(i), until)) return;
        const ULONGLONG later = GetTickCount64() + 10000;
        while (!stop_ && !Wait(s, false, GetTickCount64() + 100))
            if (GetTickCount64() > later) return;
        const ULONGLONG soon = GetTickCount64() + 5000;
        if (stop_ || !Receive(s, r, soon, 1024) || r.empty() || r[0].size() < 2 || r[0][0] != "key" ||
            !seal.Agree(r[0][1]) || !seal.Read(s, r, false, soon) || r.empty())
            return;
        auto wrong = [&](const std::string& proof) -> std::string {
            if (password_.empty()) return {};
            std::lock_guard l(lock_);
            auto& w = wrong_[from];
            const ULONGLONG now = GetTickCount64();
            if (now > w.second) w.first = 0;
            std::string why;
            if (w.first >= 5)
                why = "Too many wrong passwords. Try again in a minute";
            else if (!Same(proof, Proof(i.nonce, password_))) {
                ++w.first;
                w.second = now + 60000;
                why = "Wrong password";
            } else
                w.first = 0;
            if (wrong_.size() > 5000) wrong_.clear();
            return why;
        };
        if (r[0].size() == 3 && r[0][0] == "fetch" && files) {
            const std::string why = wrong(r[0][1]);
            if (!why.empty()) {
                Send(s, {{"no", why}}, GetTickCount64() + 2000);
                return;
            }
            if (!(load = Load(from))) {
                Send(s, {{"wait", ""}}, GetTickCount64() + 2000);
                return;
            }
            files(s, r[0][2], from, [this] { return bool(stop_); });
            return;
        }
        if (r[0].size() < 5 || r[0][0] != "join") return;
        Join j;
        j.steam = r[0][1];
        j.name = Clean(r[0][2], 32);
        j.proof = r[0][3];
        j.ticket = r[0][4];
        j.address = from;
        for (size_t k = 1; k < r.size(); ++k)
            if (r[k].size() >= 3 && r[k][0] == "mod" && GoodId(r[k][1])) {
                j.mods.push_back({r[k][1], Clean(r[k][2], 24)});
                if (r[k].size() > 3) j.hashes[r[k][1]] = r[k][3];
            } else if (r[k].size() == 2 && r[k][0] == "responder" &&
                       j.responder.size() + r[k][1].size() <= kMaxResponder)
                j.responder += r[k][1];
        std::string why;
        if (j.steam.size() > 20 || j.steam.find_first_not_of("0123456789") != std::string::npos ||
            (from.starts_with("steam.") && from.substr(6) != j.steam))
            why = "Invalid player";
        if (why.empty()) why = wrong(j.proof);
        if (why.empty())
            for (auto& m : i.mods) {
                const auto it = std::find_if(j.mods.begin(), j.mods.end(), [&](auto& x) { return x.first == m.id; });
                if (it == j.mods.end() || it->second != m.version || (!m.hash.empty() && j.hashes[m.id] != m.hash)) {
                    why = "You need " + m.name + " " + m.version;
                    break;
                }
            }
        if (why.empty() && i.max && i.players >= i.max) why = "The server is full";
        if (why.empty()) why = check(j);
        if (!why.empty()) {
            seal.Write(s, {{"no", why}}, true, GetTickCount64() + 2000);
            return;
        }
        Pass p{Random(), j.steam, j.name, from, GetTickCount64() + 120000, j.responder};
        if (p.token.empty()) return;
        {
            std::lock_guard l(lock_);
            if (passes_.size() > 100) {
                over_.push_back(passes_.front().steam);
                passes_.erase(passes_.begin());
            }
            passes_.push_back(p);
        }
        seal.Write(s, {{"ok", p.token}}, true, GetTickCount64() + 2000);
    }

    static bool Local(const in_addr& a) {
        const uint32_t ip = ntohl(a.s_addr);
        return ip >> 24 == 10 || ip >> 24 == 127 || ip >> 20 == 0xac1 || ip >> 16 == 0xc0a8 || ip >> 16 == 0xa9fe;
    }

    void Answer() {
        while (!stop_) {
            if (!Wait(found_.s, false, GetTickCount64() + 100)) continue;
            char b[64];
            sockaddr_in a{};
            int n = sizeof a;
            const int k = recvfrom(found_.s, b, sizeof b, 0, reinterpret_cast<sockaddr*>(&a), &n);
            if (k == 32 && !memcmp(b, "NM2U?", 5) && Local(a.sin_addr)) {
                const std::string r = "NM2U!" + std::to_string(port_);
                sendto(found_.s, r.data(), int(r.size()), 0, reinterpret_cast<sockaddr*>(&a), n);
            }
        }
    }
};

// ---- player --------------------------------------------------------------------------------------
class Client {  // one connection: ask, let the player decide, join
public:
    bool Ask(const std::string& ip, int port, Info& out, std::string& error) {
        const ULONGLONG t0 = GetTickCount64(), until = t0 + 3000;
        s_ = Connect(ip, port, until);
        if (!s_) {
            error = "The server does not answer";
            return false;
        }
        const ULONGLONG t1 = GetTickCount64();
        Rows r;
        if (!Send(s_.s, {{"info", std::to_string(kProtocol)}}, until) || !Receive(s_.s, r, until)) {
            error = "This is not an Unchained server";
            return false;
        }
        if (!Read(r, out, error)) return false;
        out.ping = int(t1 - t0);
        seal_ = std::make_unique<Seal>();
        if (!seal_->Agree(out.key)) {
            error = "The connection is not safe";
            return false;
        }
        return true;
    }

    // Says something after Ask that only the server can read.
    bool Tell(const Rows& r, ULONGLONG until) {
        return s_ && seal_ && Send(s_.s, {{"key", seal_->mine}}, until) && seal_->Write(s_.s, r, false, until);
    }

    std::string Enter(const Info& i, const std::string& password, Join j, std::string& error) {
        j.proof = i.password ? Proof(i.nonce, password) : "";
        Rows r{{"join", j.steam, j.name, j.proof, j.ticket}};
        for (auto& m : j.mods) {
            r.push_back({"mod", m.first, m.second});
            if (const auto h = j.hashes.find(m.first); h != j.hashes.end()) r.back().push_back(h->second);
        }
        for (size_t at = 0; at < j.responder.size(); at += kMaxText)
            r.push_back({"responder", j.responder.substr(at, kMaxText)});
        const ULONGLONG until = GetTickCount64() + 20000;  // the server waits for Steam
        if (!Tell(r, until) || !seal_->Read(s_.s, r, true, until, 4096) || r.empty() || r[0].size() < 2) {
            error = "The connection was lost";
            return {};
        }
        std::vector<uint8_t> t;
        if (r[0][0] == "ok" && r[0][1].size() == 32 && Unhex(r[0][1], t)) return r[0][1];
        error = Clean(r[0][1], 200);
        if (error.empty()) error = "The server refused";
        return {};
    }

    SOCKET Raw() const { return s_.s; }

private:
    Socket s_;
    std::unique_ptr<Seal> seal_;
};

// Servers on the local network.
inline std::vector<Address> Discover(int ms, const char* to = "255.255.255.255") {
    Init();
    std::vector<Address> r;
    Socket s(socket(AF_INET, SOCK_DGRAM, 0));
    BOOL on = TRUE;
    setsockopt(s.s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<char*>(&on), sizeof on);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(kDiscoveryPort);
    inet_pton(AF_INET, to, &a.sin_addr);
    char q[32]{};
    memcpy(q, "NM2U?", 5);
    sendto(s.s, q, 32, 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
    const ULONGLONG until = GetTickCount64() + ULONGLONG(ms);
    while (r.size() < 50 && Wait(s.s, false, until)) {
        char b[33]{};
        sockaddr_in f{};
        int n = sizeof f;
        if (recvfrom(s.s, b, 32, 0, reinterpret_cast<sockaddr*>(&f), &n) < 6 || memcmp(b, "NM2U!", 5)) continue;
        char ip[64]{};
        inet_ntop(AF_INET, &f.sin_addr, ip, sizeof ip);
        const int port = atoi(b + 5);
        if (port > 0 && port < 65536 &&
            std::none_of(r.begin(), r.end(), [&](auto& x) { return x.host == ip && x.port == port; }))
            r.push_back({ip, port});
    }
    return r;
}
}  // namespace net
