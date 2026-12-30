#pragma once

namespace alerts {
static void Close(const std::wstring& part, const char* what) {
    static const std::set<uint64_t> kinds{native::N("TextBlock"),       native::N("RichTextBlock"),
                                          native::N("CommonTextBlock"), native::N("CommonRichTextBlock"),
                                          native::N("KTextBlock"),      native::N("KRichTextBlock")};
    const uint64_t popup = native::N("W_SimplePopup_C");
    std::vector<void*> found;  // dismissed ones stick around, so there can be several
    if (!native::Alert()) return;
    native::Each([&](void* o, char*) {
        if (!kinds.count(native::ClassOf(o))) return false;
        void* a = o;
        for (int k = 0; a && k < 8 && native::ClassOf(a) != popup; ++k) a = native::Outer(a);
        if (!a || native::ClassOf(a) != popup || !native::Has(o, "GetText")) return false;
        auto r = page::Ask(o, "GetText");
        const FString* s = Game<const FString* (*)(const void*)>(off::TextToString)(r.b);
        if (FromF(s).find(part) != std::wstring::npos) found.push_back(a);
        return false;
    });
    for (void* a : found)
        if (native::Has(a, "TriggerPopupChoice_Name") && native::Has(a, "IsActivated") &&
            page::Ask(a, "IsActivated").get<bool>(0)) {
            page::Ask(a, "TriggerPopupChoice_Name", native::N("Confirm"));
            Log("%s alert closed", what);
        }
}

// the popup is a sentence around this one, in the game's language
static std::wstring NoPing() {
    static void* const library = native::Each(
        [](void* o, char*) { return native::NameOf(o) == native::N("Default__KismetTextLibrary"); });
    static wchar_t key[] = L"Matchmaking.Error.QosFailure";
    const int size = int(std::size(key));
    const auto r = page::Ask(library, "TextFromStringTable", native::N("Online_General"), FString{key, size, size});
    return FromF(Game<const FString* (*)(const void*)>(off::TextToString)(r.b + 24));
}

// the menu whines when it can't measure matchmaking. nobody here has any
static void NoMatchmaking() {
    static ULONGLONG next, first;
    const ULONGLONG now = GetTickCount64();
    if (now < next || !AtTitle()) return;
    next = now + 1000;
    if (!first) first = now;
    if (now - first < 120000) Close(NoPing(), "matchmaking");
}

// "Host closed the connection", when it only changed map
static void Moved() {
    static ULONGLONG next;
    const ULONGLONG now = GetTickCount64();
    if (now < next || !g_session.on || !g_session.moved || now - g_session.moved > 60000) return;
    next = now + 1000;
    Close(L"", "connection");
}
}
