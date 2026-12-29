// MarkdownNative — settings store implementation (INI via WritePrivateProfileString /
// GetPrivateProfileInt; the file lives in the plugin config dir).
#include "settings/settings_store.h"

#include <windows.h>

#include <mutex>
#include <unordered_map>
#include <vector>

namespace mn::settings {
namespace {

constexpr wchar_t kIniName[] = L"MarkdownNative.ini";
constexpr wchar_t kSectionSettings[] = L"Settings";
constexpr wchar_t kSectionPerFile[] = L"PerFile";

constexpr wchar_t kKeyScrollSync[] = L"ScrollSync";
constexpr wchar_t kKeyPreviewPanelVisible[] = L"PreviewPanelVisible";
constexpr wchar_t kKeyLogEnabled[] = L"LogEnabled";
constexpr wchar_t kKeyAutoShowPreview[] = L"AutoShowPreview";
constexpr wchar_t kKeyHeadingFolding[] = L"HeadingFolding";
constexpr wchar_t kKeySmoothScrolling[] = L"SmoothScrolling";
constexpr wchar_t kKeyReaderMode[] = L"ReaderMode";
constexpr wchar_t kKeyFocusMode[] = L"FocusMode";
constexpr wchar_t kKeyStatusBar[] = L"StatusBar";
constexpr wchar_t kKeyToc[] = L"Toc";

std::wstring g_iniPath;
Settings g_settings;
std::unordered_map<std::wstring, int> g_perFile;
std::mutex g_mutex; // save() may be called from the UI thread only, but be safe

std::wstring lowered(std::wstring s) {
    // ASCII lowercase is enough: keys are file paths; collisions beyond ASCII
    // are acceptable for a toggle override.
    for (wchar_t& c : s) {
        if (c >= L'A' && c <= L'Z') {
            c = c - L'A' + L'a';
        }
    }
    return s;
}

// MDN: reads the whole [PerFile] section into a growable buffer. The old fixed
// 8192-wchar buffer silently discarded EVERY override when the section was
// larger (len == capacity - 2), and save() then rewrote the section without
// them — permanent settings loss.
std::vector<wchar_t> readPerFileSection() {
    for (DWORD capacity = 4096; capacity <= (1u << 20); capacity *= 2) {
        std::vector<wchar_t> buffer(capacity, L'\0');
        SetLastError(0);
        const DWORD len = GetPrivateProfileSectionW(
            kSectionPerFile, buffer.data(), capacity, g_iniPath.c_str());
        if (len == 0) {
            return {}; // empty section (or missing file)
        }
        if (len < capacity - 2) {
            buffer.resize(len + 2);
            return buffer;
        }
        // len == capacity - 2: the section may have been truncated; retry larger.
    }
    return {}; // absurdly large section — ignore rather than risk data loss
}

} // namespace

void load(const std::wstring& configDir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_iniPath = configDir + L"\\" + kIniName;
    g_settings = Settings{};
    g_perFile.clear();

    if (configDir.empty()) {
        return;
    }
    g_settings.scrollSyncEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyScrollSync, 1, g_iniPath.c_str()) != 0;
    g_settings.previewPanelVisible =
        GetPrivateProfileIntW(kSectionSettings, kKeyPreviewPanelVisible, 1,
                              g_iniPath.c_str()) != 0;
    // MDN: log defaults to OFF in Release; opt-in via INI.
    g_settings.logEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyLogEnabled, 0, g_iniPath.c_str()) != 0;
    // MDN: backlog P1.3 — auto-show preview defaults to OFF.
    g_settings.autoShowPreview =
        GetPrivateProfileIntW(kSectionSettings, kKeyAutoShowPreview, 0, g_iniPath.c_str()) != 0;
    // MDN: backlog P1.2 — heading folding defaults to ON.
    g_settings.headingFoldingEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyHeadingFolding, 1, g_iniPath.c_str()) != 0;
    // MDN: smooth preview wheel scrolling defaults to ON (native feel);
    // opt-out for users who prefer discrete line jumps.
    g_settings.smoothScrollingEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeySmoothScrolling, 1, g_iniPath.c_str()) != 0;
    // MDN: §10 view-mode switches — defaults follow StackEdit (reader and
    // focus off; status bar and TOC visible).
    g_settings.readerModeEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyReaderMode, 0, g_iniPath.c_str()) != 0;
    g_settings.focusModeEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyFocusMode, 0, g_iniPath.c_str()) != 0;
    g_settings.statusBarEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyStatusBar, 1, g_iniPath.c_str()) != 0;
    g_settings.tocEnabled =
        GetPrivateProfileIntW(kSectionSettings, kKeyToc, 1, g_iniPath.c_str()) != 0;

    // [PerFile]: "path=0/1" lines. NamesList returns "key1\0key2\0...\0\0".
    const std::vector<wchar_t> names = readPerFileSection();
    const wchar_t* p = names.empty() ? nullptr : names.data();
    while (p != nullptr && *p != L'\0') {
        const std::wstring entry(p);
        const size_t eq = entry.rfind(L'=');
        if (eq != std::wstring::npos && eq + 1 < entry.size()) {
            const int value = (entry[eq + 1] == L'1') ? 1 : 0;
            g_perFile[lowered(entry.substr(0, eq))] = value;
        }
        p += entry.size() + 1;
    }
}

void save() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_iniPath.empty()) {
        return;
    }
    WritePrivateProfileStringW(kSectionSettings, kKeyScrollSync,
                               g_settings.scrollSyncEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyPreviewPanelVisible,
                               g_settings.previewPanelVisible ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyLogEnabled,
                               g_settings.logEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyAutoShowPreview,
                               g_settings.autoShowPreview ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyHeadingFolding,
                               g_settings.headingFoldingEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeySmoothScrolling,
                               g_settings.smoothScrollingEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyReaderMode,
                               g_settings.readerModeEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyFocusMode,
                               g_settings.focusModeEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyStatusBar,
                               g_settings.statusBarEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    WritePrivateProfileStringW(kSectionSettings, kKeyToc,
                               g_settings.tocEnabled ? L"1" : L"0",
                               g_iniPath.c_str());
    // Rewrite the whole [PerFile] section.
    WritePrivateProfileStringW(kSectionPerFile, nullptr, nullptr, g_iniPath.c_str());
    for (const auto& [path, value] : g_perFile) {
        WritePrivateProfileStringW(kSectionPerFile, path.c_str(),
                                  value == 1 ? L"1" : L"0", g_iniPath.c_str());
    }
}

const Settings& current() {
    return g_settings;
}

Settings& currentMutable() {
    return g_settings;
}

int perFileOverride(const std::wstring& filePath) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_perFile.find(lowered(filePath));
    return it == g_perFile.end() ? -1 : it->second;
}

void setPerFileOverride(const std::wstring& filePath, int value) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (value < 0) {
            g_perFile.erase(lowered(filePath));
        } else {
            g_perFile[lowered(filePath)] = value;
        }
    }
    save();
}

bool featureActiveFor(const std::wstring& filePath, bool isMarkdown) {
    const int override = perFileOverride(filePath);
    if (override >= 0) {
        return override == 1;
    }
    return isMarkdown;
}

bool shouldAutoShow(bool isMarkdownBuffer, bool settingEnabled, bool panelCurrentlyVisible) {
    return isMarkdownBuffer && settingEnabled && !panelCurrentlyVisible;
}

} // namespace mn::settings
