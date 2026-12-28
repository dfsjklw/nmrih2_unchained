// Why a server sent the player home. The game shows the same popup for every reason, so we write the reason into it.
#pragma once

namespace reason {
using ReturnFn = void (*)(void*, const FTextValue*);
static ReturnFn oReturn;
static std::wstring g_text;
static ULONGLONG g_until;

static void hkReturn(void* controller, const FTextValue* text) {
    g_text = text && text->data ? FromF(Game<const FString* (*)(const void*)>(off::TextToString)(text)) : L"";
    std::erase_if(g_text, [](wchar_t c) { return c < 32 || c == L'<' || c == L'>'; });  // somebody else wrote it
    if (g_text.size() > 200) g_text.resize(200);
    g_until = GetTickCount64() + 5000;
    oReturn(controller, text);
}

static void Tick() {
    if (g_text.empty()) return;
    if (GetTickCount64() > g_until) {
        g_text.clear();
        return;
    }
    static void* library;
    const uint64_t texts = native::N("Default__KismetTextLibrary"), popup = native::N("W_SimplePopup_C");
    if (!library) library = native::Each([&](void* o, char*) { return native::NameOf(o) == texts; });
    if (!library) return;
    void* const line = native::Each([&](void* o, char*) {
        void* in = o;
        for (int i = 0; in && i < 8 && native::ClassOf(in) != popup; ++i) in = native::Outer(in);
        if (!in || !native::Made(in, popup) || !native::Has(o, "GetText") || !native::Has(o, "SetText")) return false;
        const auto shown = page::Ask(o, "GetText");
        page::Block k;  // text, table, key
        memcpy(k.b, shown.b, sizeof(FTextValue));
        native::Do(library, "StringTableIdAndKeyFromText", k.b);
        return FromF(reinterpret_cast<const FString*>(k.b + 0x18)) == L"HostQuit";
    });
    if (!line) return;
    page::Say(line, "SetText", g_text);
    Log("sent home: %s", Narrow(g_text).c_str());
    g_text.clear();
}

static void Install() {
    const auto& s = off::ReturnToMenu;
    if (!HookSlot(s.vtable, s.offset, s.expected, (void*)hkReturn, (void**)&oReturn))
        Log("cannot show why a server was left");
}
}  // namespace reason
