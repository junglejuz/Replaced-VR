#include <windows.h>
#include <cstdio>
#include <string>

static const char* const kExportNames[] = {
#include "winhttp_proxy_names.inc"
};
static constexpr size_t kExportCount = sizeof(kExportNames) / sizeof(kExportNames[0]);

extern "C" void* g_winhttp_procs[kExportCount] = {};

static HMODULE g_realWinhttp = nullptr;
static HMODULE g_chainWinhttp = nullptr;
static HMODULE g_self = nullptr;

static std::string GetModuleDir(HMODULE mod) {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(mod, buf, MAX_PATH);
    std::string s(buf);
    size_t pos = s.find_last_of("\\/");
    return (pos == std::string::npos) ? std::string(".") : s.substr(0, pos);
}

static void ProxyLog(const std::string& modDir, const char* msg) {
    CreateDirectoryA(modDir.c_str(), nullptr);
    std::string p = modDir + "\\proxy.log";
    FILE* f = nullptr;
    if (fopen_s(&f, p.c_str(), "ab") == 0 && f) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        fprintf(f, "%02u:%02u:%02u.%03u PROXY %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
        fclose(f);
    }
}

static DWORD WINAPI LoaderThread(LPVOID) {
    std::string gameDir = GetModuleDir(g_self);
    std::string modDir = gameDir + "\\ReplacedVR";

    // Optional chain DLL if another mod also uses winhttp.dll
    std::string chainPath = gameDir + "\\winhttp_chain.dll";
    if (GetFileAttributesA(chainPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        g_chainWinhttp = LoadLibraryA(chainPath.c_str());
        ProxyLog(modDir, g_chainWinhttp ? "loaded winhttp_chain.dll" : "FAILED loading winhttp_chain.dll");
    }

    std::string nativePath = modDir + "\\ReplacedVRNative.dll";
    HMODULE hMod = LoadLibraryA(nativePath.c_str());
    if (hMod) {
        ProxyLog(modDir, "loaded ReplacedVRNative.dll");
    } else {
        char buf[256];
        snprintf(buf, sizeof(buf), "FAILED loading ReplacedVRNative.dll (err=%lu)", GetLastError());
        ProxyLog(modDir, buf);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hinst;
        DisableThreadLibraryCalls(hinst);

        char sysDir[MAX_PATH] = {};
        GetSystemDirectoryA(sysDir, MAX_PATH);
        std::string realPath = std::string(sysDir) + "\\winhttp.dll";
        g_realWinhttp = LoadLibraryA(realPath.c_str());
        if (g_realWinhttp) {
            for (size_t i = 0; i < kExportCount; i++) {
                g_winhttp_procs[i] = (void*)GetProcAddress(g_realWinhttp, kExportNames[i]);
            }
        }
        HANDLE th = CreateThread(nullptr, 0, LoaderThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_realWinhttp) FreeLibrary(g_realWinhttp);
    }
    return TRUE;
}
