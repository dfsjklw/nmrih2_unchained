#include <windows.h>

// ---- dsound.dll forwarding ----------------------------------------------------------------------
static FARPROC Real(const char* name) {
    static HMODULE m = [] {
        wchar_t p[MAX_PATH];
        GetSystemDirectoryW(p, MAX_PATH);
        wcscat_s(p, L"\\dsound.dll");
        return LoadLibraryW(p);
    }();
    return m ? GetProcAddress(m, name) : nullptr;
}

using P = void*;
#define FWD(name, n_args, n_vals)                                               \
    extern "C" HRESULT WINAPI proxy_##name n_args {                             \
        static auto f = reinterpret_cast<HRESULT(WINAPI*) n_args>(Real(#name)); \
        return f ? f n_vals : E_FAIL;                                           \
    }
FWD(DirectSoundCreate, (P a, P b, P c), (a, b, c))
FWD(DirectSoundEnumerateA, (P a, P b), (a, b))
FWD(DirectSoundEnumerateW, (P a, P b), (a, b))
FWD(DllCanUnloadNow, (), ())
FWD(DllGetClassObject, (P a, P b, P c), (a, b, c))
FWD(DirectSoundCaptureCreate, (P a, P b, P c), (a, b, c))
FWD(DirectSoundCaptureEnumerateA, (P a, P b), (a, b))
FWD(DirectSoundCaptureEnumerateW, (P a, P b), (a, b))
FWD(GetDeviceID, (P a, P b), (a, b))
FWD(DirectSoundFullDuplexCreate, (P a, P b, P c, P d, P e, DWORD f_, P g, P h, P i, P j),
    (a, b, c, d, e, f_, g, h, i, j))
FWD(DirectSoundCreate8, (P a, P b, P c), (a, b, c))
FWD(DirectSoundCaptureCreate8, (P a, P b, P c), (a, b, c))
