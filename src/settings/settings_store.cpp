// MarkdownNative — settings store implementation (INI via WritePrivateProfileString /
// GetPrivateProfileInt; the file lives in the plugin config dir).
#include "settings/settings_store.h"

#include <windows.h>

#include <mutex>
#include <unordered_map>

namespace mn::settings {
namespace {

constexpr wchar_t kIniName[] = L"MarkdownNative.ini";
constexpr wchar_t kSectionSettings[] = L"Settings";
constexpr wchar_t kSectionPerFile[] = L"PerFile";

constexpr wchar_t kKeyScrollSync[] = L"ScrollSync";
constexpr wchar_t kKeyPreviewPanelVisible[] = L"PreviewPanelVisible";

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
        GetPrivateProfileIntW(kSectionSettings, kKeyPreviewPanelVisible, 1, g_iniPath.c_str()) != 0;

    // [PerFile]: "path=0/1" lines. NamesList returns "key1\0key2\0...\0\0".
    wchar_t names[8192]{};
    const DWORD len = GetPrivateProfileSectionW(kSectionPerFile, names,
                                                 static_cast<DWORD>(sizeof(names) / sizeof(wchar_t)),
                                                 g_iniPath.c_str());
    if (len == 0 || len >= sizeof(names) / sizeof(wchar_t) - 2) {
        return; // empty or truncated — keep defaults
    }
    const wchar_t* p = names;
    while (*p != L'\0') {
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

} // namespace mn::settings
