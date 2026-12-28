// Calling the engine: functions by address or slot, and its texts.
#pragma once

template <class F>
static F Game(uint32_t rva) {
    return reinterpret_cast<F>(Base() + rva);
}

template <class F>
static F Slot(void* o, int at) {
    return reinterpret_cast<F>(At<void**>(o, 0)[at / 8]);
}

struct FString {
    wchar_t* data;
    int num, max;
};

static std::wstring Wide(const std::string& s) {
    std::wstring w(s.size() + 1, 0);
    w.resize(size_t(std::max(0, MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())))));
    return w;
}

static std::string Utf8(const std::wstring& w) {
    std::string s(w.size() * 3 + 1, 0);
    s.resize(size_t(std::max(
        0, WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr))));
    return s;
}

static std::wstring FromF(const FString* s) {
    return s && s->data && s->num > 1 && s->num < 8192 ? std::wstring(s->data, size_t(s->num) - 1) : std::wstring();
}

static void SetF(FString* s,
                 const std::wstring& t) {  // the engine frees it, so it must come from the engine's allocator
    auto* p = static_cast<wchar_t*>(Game<void* (*)(size_t)>(off::Malloc)((t.size() + 1) * 2));
    if (!p) return;
    memcpy(p, t.c_str(), (t.size() + 1) * 2);
    if (s->data) Game<void (*)(void*)>(off::Free)(s->data);
    *s = {p, int(t.size()) + 1, int(t.size()) + 1};
}

struct FTextValue {  // an engine text, released at the end
    void* data = nullptr;
    void* flags = nullptr;

    explicit FTextValue(const std::wstring& t) {
        const FString s{const_cast<wchar_t*>(t.c_str()), int(t.size()) + 1, int(t.size()) + 1};
        Game<void* (*)(void*, const FString*)>(off::TextFromString)(this, &s);
    }

    ~FTextValue() {
        if (data) Slot<uint32_t (*)(void*)>(data, 0x10)(data);
    }

    FTextValue(const FTextValue&) = delete;
    FTextValue& operator=(const FTextValue&) = delete;
};

// Work from other threads that the game window does.
static constexpr UINT kRun = WM_APP + 0x55b;

// An error in a thread would close the game.
template <class F>
static void Background(F f) {
    std::thread([f = std::move(f)]() mutable {
        try {
            f();
        } catch (const std::exception& e) {
            Log("background work failed: %s", e.what());
        }
    }).detach();
}

static void OnGameThread(std::function<void()> f) {
    auto* p = new std::function<void()>(std::move(f));
    if (!PostMessageW(g_window, kRun, 0, reinterpret_cast<LPARAM>(p))) delete p;
}
