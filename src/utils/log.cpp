#include "utils/log.h"

#include <windows.h>

#include <cstdio>

namespace mn::utils {

bool Log::m_enabled = false;
namespace {
HANDLE g_logFile = INVALID_HANDLE_VALUE;
}

void Log::init(const std::wstring& dir, bool enabled) {
    shutdown();
    m_enabled = enabled;
    if (!enabled || dir.empty()) {
        return;
    }
    CreateDirectoryW(dir.c_str(), nullptr); // may already exist
    const std::wstring path = dir + L"\\MarkdownNative.log";
    g_logFile = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void Log::shutdown() {
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    m_enabled = false;
}

bool Log::isEnabled() { return m_enabled; }

void Log::write(Level level, const std::string& msg) {
    if (!m_enabled || g_logFile == INVALID_HANDLE_VALUE) {
        return;
    }
    const char* tag = "INFO";
    switch (level) {
    case Level::Warn: tag = "WARN"; break;
    case Level::Error: tag = "ERROR"; break;
    case Level::Info: break;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char header[64]{};
    const int headerLen = snprintf(header, sizeof(header),
                                   "[%04u-%02u-%02u %02u:%02u:%02u.%03u] %s: ",
                                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                                   st.wSecond, st.wMilliseconds, tag);
    if (headerLen <= 0) {
        return;
    }
    DWORD written = 0;
    WriteFile(g_logFile, header, static_cast<DWORD>(headerLen), &written, nullptr);
    WriteFile(g_logFile, msg.data(), static_cast<DWORD>(msg.size()), &written, nullptr);
    WriteFile(g_logFile, "\r\n", 2, &written, nullptr);
    FlushFileBuffers(g_logFile);
}

} // namespace mn::utils
