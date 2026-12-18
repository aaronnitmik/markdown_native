# WebView2 SDK (vendored)

## ✅ Статус: полный набор заголовков WebView2 SDK — ЗАВЕНДОРЕН

`include/` содержит официальный заголовочный слой NuGet-пакета
`Microsoft.Web.WebView2` **1.0.4370.26**.
Плагин можно собирать с `MDN_HAS_WEBVIEW2=1`.

## Заголовки

| Файл | Размер | SHA256 |
|---|---|---|
| `include/WebView2.h` | 2 951 155 | `4E47763725F507235E8A12F35B9F41D7E348586153414C39FC1E9108875C181F` |
| `include/WebView2EnvironmentOptions.h` | 19 500 | `F422E264F7C73E65F5CA5013E032E4D3F97CD588EB7C69E1B84A3DD6B07A442A` |

Это ровно содержимое `build/native/include/` из .nupkg (Win32 C/C++ API,
MIDL-генерация: `ICoreWebView2`, `ICoreWebView2Environment`,
`ICoreWebView2Controller`, `CreateCoreWebView2EnvironmentWithOptions` и т.д.).
WinRT-слой (`build/native/include-winrt/`) для Win32-плагина не копировался.

## Источник и верификация

- Скачан официальный .nupkg: `https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4370.26`
  (9 829 410 байт).
- SHA512 .nupkg = `eb2faf9a00433ffd5879266242df494528f7c397df7622ffbaefd2c08437852832bea727446ba784ebf01861b958eac3a75e741ba30ff098d11bc02d5b9159e7`
  — **совпадает** со значением, зафиксированным в
  `vcpkg\ports\webview2-sdk\portfile.cmake` (vcpkg recipe), т.е. это в точности
  тот артефакт, который vcpkg раздаёт как webview2-sdk 1.0.4370.26.
- Заголовки скопированы из распакованного пакета байт-в-байт (SHA256
  исходника и копии совпадают).
- Лицензия: BSD-подобная Microsoft (см. `LICENSE.txt` внутри .nupkg;
  `nuspec`: `<id>Microsoft.Web.WebView2</id> <version>1.0.4370.26</version>`,
  автор Microsoft, requireLicenseAcceptance=false).

## Загрузчик

| Файл | Версия (FileVersion) | Размер | SHA256 |
|---|---|---|---|
| `loader/x64/WebView2Loader.dll` | 1.0.3856.49 | 161 864 | `EB5335EDEAA6F2122C044E82AAB2351DC8C9B4E0FE5E578C71922FB61BE285E7` |
| `loader/x86/WebView2Loader.dll` | 1.0.3856.49 | 121 928 | `04814B2C59314C6452D61B821A4A3A5C5F8E8577B55B985F6A7A4B59F8907EC5` |

Оба файла подписаны Authenticode (CN=Microsoft Corporation), статус подписи Valid.
Источник loader-DLL: `pywebview` 6.2.1 wheel, файлы скопированы 2026-12-18.

Расхождение версий loader (1.0.3856.49) и заголовков (1.0.4370.26) допустимо:
Win32-API WebView2 стабилен (все интерфейсы `ICoreWebView2*` наследуются
обратно совместимо), loader экспортирует `CreateCoreWebView2EnvironmentWithOptions`
с той же сигнатурой. Динамическая загрузка (`LoadLibrary` + `GetProcAddress`)
от заголовочной версии не зависит.

## Проверка компиляции (2026-12-19)

Тестовый TU с `#include <WebView2.h>`, `<WebView2EnvironmentOptions.h>`,
`Microsoft::WRL::ComPtr<ICoreWebView2Environment/Controller/CoreWebView2>` и вызовом
`CreateCoreWebView2EnvironmentWithOptions` собран MSVC 19.44.35230
(`cl.exe` 14.44.35207, VS2022) с ключами `/std:c++20 /permissive- /utf-8 /W4 /EHsc`:

- **x64**: exit 0, предупреждений нет — OK
- **x86 (cross)**: exit 0, предупреждений нет — OK

Требуемые include-пути помимо `third_party/webview2/include`: MSVC include,
Windows SDK 10.0.26100.0 (`um`, `ucrt`, `shared`, `winrt`, `cppwinrt`) —
`WebView2.h` подтягивает `EventToken.h` из `um\winrt`-слоя SDK (полный список
см. в сборочной конфигурации проекта). При сборке через vcvars/VS-проект
эти пути добавляются автоматически.

## Что НЕ входит в вендор (намеренно)

- Import-библиотеки `WebView2Loader.dll.lib` (x64/x86) — плагин грузит loader
  динамически (`LoadLibrary`), lib не нужен.
- WinRT-слой (`include-winrt/`, `Microsoft.Web.WebView2.Core.winmd`) — не нужен
  для Win32-плагина.
- Экспериментальные заголовки в этой версии пакета не поставляются отдельными
  файлами (в 1.0.4370.26 всё стабильное API — в едином `WebView2.h`).
