# MarkdownNative

WYSIWYG Markdown editor for Notepad++: a port of the [StackEdit](https://github.com/benweet/stackedit)
display core (markdown-it, section-based rendering, bidirectional scroll sync)
into a docked WebView2 panel. The source stays in Scintilla; the live preview sits right next to it.

- Display core decision: [docs/adr/0001-stackedit-blueprint-webview2-port.md](docs/adr/0001-stackedit-blueprint-webview2-port.md)

The preview updates as you type and follows the active document.

## Building

Requirements: Visual Studio 2022 (MSVC v143, C++), CMake ≥ 3.24, Notepad++ ≥ 8.4 for installation.

```powershell
cmake --preset win-x64-debug
cmake --build --preset win-x64-debug
ctest --preset win-x64-debug          # if tests are built (see below)
```

Presets: `win-{x64,x86}-{debug,release}`; output — `build/<preset>/MarkdownNative.dll`.

Tests (GoogleTest via FetchContent) need network access on first configuration. Offline:

```powershell
cmake --preset win-x64-debug -DMDN_BUILD_TESTS=OFF
# or point to a local googletest tree:
cmake --preset win-x64-debug -DMDN_GTEST_SOURCE_DIR=C:/path/to/googletest
```

## Local installation into Notepad++

```powershell
scripts/dev_install.ps1                 # per-user: %APPDATA%\Notepad++\plugins\MarkdownNative\
scripts/dev_install.ps1 -Npp "C:\Program Files\Notepad++" -Arch x64 -Config Debug
```

Notepad++ must be closed. The DLL is placed into `plugins/MarkdownNative/MarkdownNative.dll`
together with `WebView2Loader.dll`.

## License

Apache-2.0 (mandatory due to porting StackEdit code). Ported files retain attribution.
