# MarkdownNative

WYSIWYG Markdown-редактор для Notepad++: порт ядра отображения [StackEdit](https://github.com/benweet/stackedit)
(markdown-it, посекционный рендер, двунаправленный scroll sync, кликабельные task-list чекбоксы)
в docked-панель WebView2. Исходник остаётся в Scintilla, живое превью — рядом.

- Решение о ядре отображения: [docs/adr/0001-stackedit-blueprint-webview2-port.md](docs/adr/0001-stackedit-blueprint-webview2-port.md)


## Сборка

Требуется: Visual Studio 2022 (MSVC v143, C++), CMake ≥ 3.24, Notepad++ ≥ 8.4 для установки.

```powershell
cmake --preset win-x64-debug
cmake --build --preset win-x64-debug
ctest --preset win-x64-debug          # если собраны тесты (см. ниже)
```

Пресеты: `win-{x64,x86}-{debug,release}`; результат — `build/<preset>/MarkdownNative.dll`.

Тесты (GoogleTest через FetchContent) требуют сети при первой конфигурации. Офлайн:

```powershell
cmake --preset win-x64-debug -DMDN_BUILD_TESTS=OFF
# или указать локальное дерево googletest:
cmake --preset win-x64-debug -DMDN_GTEST_SOURCE_DIR=C:/path/to/googletest
```

## Локальная установка в Notepad++

```powershell
scripts/dev_install.ps1                 # per-user: %APPDATA%\Notepad++\plugins\MarkdownNative\
scripts/dev_install.ps1 -Npp "C:\Program Files\Notepad++" -Arch x64 -Config Debug
```

Notepad++ должен быть закрыт. DLL кладётся в `plugins/MarkdownNative/MarkdownNative.dll`
вместе с `WebView2Loader.dll`.

## Лицензия

Apache-2.0 (обязательна из-за порта кода StackEdit). Файлы порта сохраняют attribution.

