#pragma once
#include <windows.h>
#include <share.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

namespace rlog {

inline std::mutex g_mtx;
inline FILE* g_file = nullptr;
inline std::string g_dir;

inline void Init(const std::string& modDir, const char* filename = "ReplacedVR.log") {
    std::lock_guard<std::mutex> lock(g_mtx);
    g_dir = modDir;
    CreateDirectoryA(modDir.c_str(), nullptr);
    std::string path = modDir + "\\" + filename;
    if (g_file) { fclose(g_file); g_file = nullptr; }
    // _SH_DENYWR allows external tools (logdigest, PowerShell) to read the log live while the game runs!
    g_file = _fsopen(path.c_str(), "wb", _SH_DENYWR);
}

inline void Close() {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_file) { fflush(g_file); fclose(g_file); g_file = nullptr; }
}

inline void Write(const char* fmt, ...) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char line[2120];
    int n = snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u %s\r\n",
                     st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_file && n > 0) {
        fwrite(line, 1, (size_t)n, g_file);
        fflush(g_file);
    }
    OutputDebugStringA(line);
}

} // namespace rlog
