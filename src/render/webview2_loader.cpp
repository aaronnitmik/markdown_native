#include "render/webview2_loader.h"

#include <windows.h>

#include "utils/log.h"
#include "utils/str.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace mn::render {
namespace {

HMODULE g_loaderDll = nullptr;
bool g_loaded = false;

} // namespace

std::wstring pluginDllDirectory() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, MAX_PATH);
    std::wstring dir(path);
    const auto slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        dir.resize(slash);
    }
    return dir;
}

LoaderResult loadWebView2Loader() {
    if (g_loaded) {
        return g_loaderDll ? LoaderResult::Ok : LoaderResult::DllNotFound;
    }
    g_loaded = true;

    const std::wstring dllPath = pluginDllDirectory() + L"\\WebView2Loader.dll";
    g_loaderDll = LoadLibraryW(dllPath.c_str());
    if (g_loaderDll == nullptr) {
        utils::Log::warn("WebView2Loader.dll not found next to plugin DLL: " +
                         utils::wideToUtf8(dllPath));
        return LoaderResult::DllNotFound;
    }
    const auto proc = reinterpret_cast<FARPROC>(
        GetProcAddress(g_loaderDll, "CreateCoreWebView2EnvironmentWithOptions"));
    if (proc == nullptr) {
        utils::Log::warn(
            "WebView2Loader.dll: CreateCoreWebView2EnvironmentWithOptions export missing");
        return LoaderResult::SymbolNotFound;
    }
    utils::Log::info("WebView2Loader.dll loaded");
    return LoaderResult::Ok;
}

HMODULE pluginModuleHandle() {
    return reinterpret_cast<HMODULE>(&__ImageBase);
}

HMODULE webview2LoaderModule() {
    return g_loaderDll;
}

} // namespace mn::render
