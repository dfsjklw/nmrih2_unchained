// goes at the end of a native mod: UNCHAINED_NATIVE(namespace with Load and Event). see unchained.h
#pragma once
#define UNCHAINED_NATIVE(ns)                                                                       \
    char* Unchained_Image = nullptr;                                                               \
    extern "C" __declspec(dllexport) void Unchained_Test(char* image) { Unchained_Image = image; } \
    extern "C" __declspec(dllexport) bool Unchained_Load(const UnchainedApi* api, void* self) {    \
        return api->version >= UNCHAINED_API && ns::Load(api, self);                               \
    }                                                                                              \
    extern "C" __declspec(dllexport) bool Unchained_Event(int event, intptr_t arg) { return ns::Event(event, arg); }
