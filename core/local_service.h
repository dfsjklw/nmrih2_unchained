// Answers the game's web requests on this PC. The game gets a loopback address in place of the publisher's (guard.h).
// One function (backend.h) handles what comes in and writes the reply. Every request ends here.
#pragma once
#include "json.h"
#include "net.h"

namespace local {
struct Request {
    std::string method, path, body, host, target;
};

struct Reply {
    int status = 200;
    std::string body;
};

inline std::string Lower(std::string s) {
    for (auto& c : s) c = char(tolower(uint8_t(c)));
    return s;
}

inline bool FromPublisher(const std::string& host) {
    return host.ends_with(".tbsgameservices.io") || host.ends_with(".playfabapi.com");
}

class Service {
public:
    std::function<Reply(const Request&)> answer;

    ~Service() { Stop(); }

    bool Start() {
        net::Init();
        key_ = net::Random();
        if (key_.empty()) return false;
        listen_ = net::Socket(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        if (!listen_ || bind(listen_.s, reinterpret_cast<sockaddr*>(&a), n) || listen(listen_.s, 32) ||
            getsockname(listen_.s, reinterpret_cast<sockaddr*>(&a), &n)) {
            listen_.Close();
            return false;
        }
        port_ = ntohs(a.sin_port);
        stop_ = false;
        thread_ = std::thread([this] { Loop(); });
        return true;
    }

    void Stop() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        while (busy_) Sleep(5);
        listen_.Close();
    }

    // The address the game asks instead. The key keeps web pages and other programs from using it.
    std::string Url(const std::string& url) const {
        if (!url.starts_with("https://")) return {};
        const size_t p = url.find('/', 8);
        const std::string host = Lower(url.substr(8, p - 8));
        if (!FromPublisher(host) ||
            host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos)
            return {};
        return "http://127.0.0.1:" + std::to_string(port_) + "/" + key_ + "/" + host +
               (p == std::string::npos ? "/" : url.substr(p));
    }

    int Port() const { return port_; }

private:
    void Loop() {
        while (!stop_) {
            if (!net::Wait(listen_.s, false, GetTickCount64() + 100)) continue;
            auto s = std::make_shared<net::Socket>(accept(listen_.s, nullptr, nullptr));
            if (!*s) continue;
            if (busy_ >= 48) continue;
            ++busy_;
            std::thread([this, s] {
                try {
                    Serve(s->s);
                } catch (const std::exception&) {}
                s->Close();
                --busy_;
            }).detach();
        }
    }

    static void Send(SOCKET s, const Reply& r) {
        const std::string text =
            "HTTP/1.1 " + std::to_string(r.status) +
            " x\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: " + std::to_string(r.body.size()) +
            "\r\nConnection: close\r\n\r\n" + r.body;
        net::Transfer(s, const_cast<char*>(text.data()), text.size(), true, GetTickCount64() + 30000);
    }

    void Serve(SOCKET s) {
        const ULONGLONG until = GetTickCount64() + 30000;
        std::string in;
        size_t head;
        char b[8192];
        const auto more = [&] {
            if (!net::Wait(s, false, until)) return false;
            const int k = recv(s, b, sizeof b, 0);
            if (k <= 0) return false;
            in.append(b, size_t(k));
            return true;
        };
        while ((head = in.find("\r\n\r\n")) == std::string::npos)
            if (in.size() > 65536 || !more()) return;
        Request q;
        const std::string top = in.substr(0, head);
        in.erase(0, head + 4);
        size_t line = top.find("\r\n");
        const std::string first = top.substr(0, line);
        const size_t x = first.find(' '), y = first.rfind(' ');
        if (x == std::string::npos || y <= x) return;
        q.method = first.substr(0, x);
        q.path = first.substr(x + 1, y - x - 1);
        size_t size = 0;
        while (line != std::string::npos) {
            const size_t e = top.find("\r\n", line + 2);
            const std::string l = top.substr(line + 2, e == std::string::npos ? e : e - line - 2);
            if (const size_t c = l.find(':'); c != std::string::npos) {
                std::string v = l.substr(c + 1);
                v.erase(0, v.find_first_not_of(' '));
                const std::string k = Lower(l.substr(0, c));
                if (k == "content-length") size = strtoul(v.c_str(), nullptr, 10);
                if (k == "transfer-encoding") return Send(s, {411, {}});
                if (k == "expect") {
                    char go[] = "HTTP/1.1 100 Continue\r\n\r\n";
                    net::Transfer(s, go, sizeof go - 1, true, until);
                }
            }
            line = e;
        }
        if (size > (16u << 20)) return Send(s, {413, {}});
        while (in.size() < size)
            if (!more()) return;
        q.body = in.substr(0, size);
        const std::string mine = "/" + key_ + "/";
        if (!q.path.starts_with(mine)) return Send(s, {403, {}});
        const std::string rest = q.path.substr(mine.size());
        const size_t p = rest.find('/');
        if (p == std::string::npos) return Send(s, {404, {}});
        q.host = rest.substr(0, p);
        q.target = rest.substr(p);
        if (!FromPublisher(q.host)) return Send(s, {403, {}});
        Send(s, answer(q));
    }

    net::Socket listen_;
    std::thread thread_;
    std::atomic<bool> stop_{true};
    std::atomic<int> busy_{0};
    std::string key_;
    int port_ = 0;
};
}  // namespace local
