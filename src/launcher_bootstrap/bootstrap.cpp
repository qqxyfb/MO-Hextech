// MO-Hextech x64 CLR bootstrap for the launcher process (injected into clientdx.exe).
// Built with static MinGW-w64 linking: depends only on Windows system DLLs (kernel32.dll
// and msvcrt.dll), so player machines need no VC++ redistributable installed.
// COM interfaces are invoked via explicit vtable slots (no C++ vtable inheritance layout
// or devirtualization assumptions); GUIDs match official mscoree MetaHost.h.

#include <windows.h>

// Minimal CRT symbols sometimes referenced by compiler codegen in freestanding builds.
extern "C" int _fltused = 0;
extern "C" void* __cdecl memset(void* p, int c, size_t n) {
    unsigned char* d = static_cast<unsigned char*>(p);
    for (size_t i = 0; i < n; ++i) d[i] = static_cast<unsigned char>(c);
    return p;
}
extern "C" void* __cdecl memcpy(void* dst, const void* src, size_t n) {
    unsigned char* d = static_cast<unsigned char*>(dst);
    const unsigned char* s = static_cast<const unsigned char*>(src);
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

namespace {

static HMODULE g_selfModule = nullptr;

static const GUID kClsidClrMetaHost =
    { 0x9280188d, 0x0e8e, 0x4867, { 0xb3, 0x0c, 0x7f, 0xa8, 0x38, 0x84, 0xe8, 0xde } };
static const GUID kIidClrMetaHost =
    { 0xd332db9e, 0xb9b3, 0x4125, { 0x82, 0x07, 0xa1, 0x48, 0x84, 0xf5, 0x32, 0x16 } };
static const GUID kIidClrRuntimeInfo =
    { 0xbd39d1d2, 0xba2f, 0x486a, { 0x89, 0xb0, 0xb4, 0xb0, 0xcb, 0x46, 0x68, 0x91 } };
static const GUID kClsidClrRuntimeHost =
    { 0x90f1a06e, 0x7712, 0x4762, { 0x86, 0xb5, 0x7a, 0x5e, 0xba, 0x6b, 0xdb, 0x02 } };
static const GUID kIidClrRuntimeHost =
    { 0x90f1a06c, 0x7712, 0x4762, { 0x86, 0xb5, 0x7a, 0x5e, 0xba, 0x6b, 0xdb, 0x02 } };

// Vtable slot signatures (all COM methods use the standard Windows x64 ABI, self in RCX).
typedef HRESULT (WINAPI* GetRuntimeFn)(void* self, LPCWSTR version, const GUID* iid, void** out);
typedef HRESULT (WINAPI* GetInterfaceFn)(void* self, const GUID* clsid, const GUID* iid, void** out);
typedef HRESULT (WINAPI* HostNoArgFn)(void* self);
typedef HRESULT (WINAPI* ExecuteInDefaultAppDomainFn)(void* self, LPCWSTR assemblyPath,
    LPCWSTR typeName, LPCWSTR methodName, LPCWSTR argument, DWORD* returnValue);
typedef ULONG (WINAPI* ReleaseFn)(void* self);

typedef HRESULT (WINAPI* CLRCreateInstanceFn)(const GUID* clsid, const GUID* iid, void** out);

// Vtable indices (slots 0..2 are IUnknown::QueryInterface / AddRef / Release).
static const unsigned kSlotGetRuntime = 3;                  // ICLRMetaHost
static const unsigned kSlotGetInterface = 9;                // ICLRRuntimeInfo
static const unsigned kSlotHostStart = 3;                   // ICLRRuntimeHost
static const unsigned kSlotExecuteInDefaultAppDomain = 11;  // ICLRRuntimeHost
static const unsigned kSlotRelease = 2;                     // IUnknown

static void releaseCom(void* p) {
    if (!p) return;
    ReleaseFn rel = reinterpret_cast<ReleaseFn>((*(void***)p)[kSlotRelease]);
    rel(p);
}

static void appendText(LPWSTR dst, LPCWSTR src, DWORD maxChars) {
    DWORD n = lstrlenW(dst);
    DWORD i = 0;
    while (src[i] && n + 1 < maxChars) { dst[n++] = src[i++]; }
    dst[n] = L'\0';
}

static void appendHex32(LPWSTR dst, DWORD value, DWORD maxChars) {
    wchar_t hex[11];
    hex[0] = L'0'; hex[1] = L'x';
    const wchar_t digits[] = L"0123456789ABCDEF";
    for (int i = 0; i < 8; ++i) hex[2 + i] = digits[(value >> (28 - 4 * i)) & 0xF];
    hex[10] = L'\0';
    appendText(dst, hex, maxChars);
}

static void writeLogLine(LPCWSTR line) {
    wchar_t path[MAX_PATH];
    path[0] = L'\0';
    if (!g_selfModule || !GetModuleFileNameW(g_selfModule, path, MAX_PATH)) return;
    DWORD len = lstrlenW(path);
    while (len > 0 && path[len - 1] != L'\\') --len;
    if (len == 0) return;
    path[len] = L'\0';
    appendText(path, L"bootstrap.log", MAX_PATH);

    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    char narrow[512];
    int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, narrow, sizeof(narrow), nullptr, nullptr);
    if (n > 1) {
        DWORD written = 0;
        WriteFile(h, narrow, static_cast<DWORD>(n - 1), &written, nullptr);
        const char crlf[2] = { '\r', '\n' };
        WriteFile(h, crlf, 2, &written, nullptr);
    }
    CloseHandle(h);
}

static void writeStep(const wchar_t* name, HRESULT hr) {
    wchar_t buf[256];
    buf[0] = L'\0';
    appendText(buf, L"[bootstrap] ", 256);
    appendText(buf, name, 256);
    appendText(buf, L" hr=", 256);
    appendHex32(buf, static_cast<DWORD>(hr), 256);
    writeLogLine(buf);
}

static void copyWide(LPWSTR dst, LPCWSTR src, DWORD maxChars) {
    dst[0] = L'\0';
    appendText(dst, src, maxChars);
}

static DWORD WINAPI workerProc(LPVOID) {
    void* meta = nullptr;
    void* info = nullptr;
    void* host = nullptr;

    HMODULE mscoree = LoadLibraryW(L"mscoree.dll");
    if (!mscoree) { writeLogLine(L"[bootstrap] LoadLibrary mscoree failed"); return 1; }
    CLRCreateInstanceFn createInstance = reinterpret_cast<CLRCreateInstanceFn>(
        GetProcAddress(mscoree, "CLRCreateInstance"));
    if (!createInstance) { writeLogLine(L"[bootstrap] CLRCreateInstance missing"); return 2; }

    HRESULT hr = createInstance(&kClsidClrMetaHost, &kIidClrMetaHost, &meta);
    writeStep(L"CLRCreateInstance", hr);
    if (FAILED(hr) || !meta) return 3;

    GetRuntimeFn getRuntime = reinterpret_cast<GetRuntimeFn>((*(void***)meta)[kSlotGetRuntime]);
    hr = getRuntime(meta, L"v4.0.30319", &kIidClrRuntimeInfo, &info);
    writeStep(L"GetRuntime", hr);
    if (FAILED(hr) || !info) { releaseCom(meta); return 4; }

    GetInterfaceFn getInterface = reinterpret_cast<GetInterfaceFn>((*(void***)info)[kSlotGetInterface]);
    hr = getInterface(info, &kClsidClrRuntimeHost, &kIidClrRuntimeHost, &host);
    writeStep(L"GetInterface", hr);
    if (FAILED(hr) || !host) { releaseCom(info); releaseCom(meta); return 5; }

    HostNoArgFn hostStart = reinterpret_cast<HostNoArgFn>((*(void***)host)[kSlotHostStart]);
    hr = hostStart(host);
    writeStep(L"Start", hr);
    // S_FALSE (0x1) means the CLR is already running in this process; that is fine.
    if (FAILED(hr)) { releaseCom(host); releaseCom(info); releaseCom(meta); return 6; }

    wchar_t dirPath[MAX_PATH];
    wchar_t dllPath[MAX_PATH];
    copyWide(dllPath, L"", MAX_PATH);
    if (!GetModuleFileNameW(g_selfModule, dirPath, MAX_PATH)) dirPath[0] = L'\0';
    DWORD len = lstrlenW(dirPath);
    while (len > 0 && dirPath[len - 1] != L'\\') --len;
    if (len > 0) dirPath[len] = L'\0';

    copyWide(dllPath, dirPath, MAX_PATH);
    appendText(dllPath, L"HEX.SkirmishBridge.dll", MAX_PATH);

    DWORD managedResult = 0xFFFFFFFF;
    ExecuteInDefaultAppDomainFn execFn = reinterpret_cast<ExecuteInDefaultAppDomainFn>(
        (*(void***)host)[kSlotExecuteInDefaultAppDomain]);
    hr = execFn(host, dllPath, L"HexBridgeBootstrap", L"Run", dirPath, &managedResult);
    writeStep(L"ExecuteInDefaultAppDomain", hr);
    writeStep(L"ManagedReturnValue", static_cast<HRESULT>(managedResult));
    writeLogLine(L"[bootstrap] finished");

    releaseCom(host);
    releaseCom(info);
    releaseCom(meta);
    return (SUCCEEDED(hr) && managedResult == 0) ? 0u : 7u;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hinst;
        DisableThreadLibraryCalls(hinst);
        HANDLE thread = CreateThread(nullptr, 0, workerProc, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
