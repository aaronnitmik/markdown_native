# Handoff: MarkdownNative 0.6.11 validation

Дата последнего обновления: 2026-12-27 13:15 (Europe/Moscow).
Этот файл — краткая точка восстановления состояния для продолжения работы
после потери контекста.

## Текущее состояние Git

- Ветка: `main`.
- Последний коммит: `17f73f2` —
  `fix(packaging): ship MarkdownNative 0.6.11 with a Plugins Admin compatible ZIP`.
- В рабочем дереве есть **незакоммиченные** изменения:
  - `CMakeLists.txt`;
  - `cmake/package.cmake`;
  - `AGENTS.md` (в `.gitignore`, поэтому не отражается в `git status`) — добавлены
    обязательная ссылка на этот журнал в начале и §21 «Передача состояния и
    восстановление контекста».
- `docs/HANDOFF.md` пока не закоммичен.
- Временный диагностический файл `mdn-trace.txt` удалён и не должен попадать
  в репозиторий.
- Ни одно из рабочих изменений пока не закоммичено.

## Сделанные изменения в рабочем дереве

### `CMakeLists.txt`

Для GoogleTest discovery включены:

```cmake
gtest_discover_tests(mdn_tests
    DISCOVERY_TIMEOUT 30
    DISCOVERY_MODE PRE_TEST)
```

Цель — не запускать discovery как post-build шаг и переживать медленный
Windows runner (стандартный таймаут 5 секунд).

### `cmake/package.cmake`

Упаковка Plugins Admin ZIP теперь явно перечисляет только нужные файлы:

```text
MarkdownNative.dll
WebView2Loader.dll
preview/index.html
preview/mdn-preview.js
README.md
LICENSE
docs/CHANGELOG.md
```

Дополнительно добавлена проверка: ZIP не должен содержать явных directory
entries (строк, оканчивающихся на `/`). Это требование совместимости с
Plugins Admin.

## Проведённые проверки

### Тесты

Успешно выполнены:

```powershell
ctest --preset win-x64-debug --output-on-failure
ctest --preset win-x86-debug --output-on-failure
```

Результат для обеих архитектур: **40/40 tests passed**.

### Сборка и упаковка

Успешно выполнена цель `package` для пресетов:

- `win-x64-debug`;
- `win-x64-release`;
- `win-x86-debug`;
- `win-x86-release`.

Артефакты созданы в:

```text
build/win-x64-debug/dist/MarkdownNative-0.6.11-x64.zip
build/win-x64-release/dist/MarkdownNative-0.6.11-x64.zip
build/win-x86-debug/dist/MarkdownNative-0.6.11-x86.zip
build/win-x86-release/dist/MarkdownNative-0.6.11-x86.zip
```

В каждом ZIP проверены 7 файлов из списка выше; directory entries отсутствуют.

## Проверка GUP/Plugins Admin (2026-12-27 — ПОЛНАЯ, все сценарии PASS)

### Ранее: прямой запуск GUP

Прямой запуск `GUP.exe` с рабочим каталогом `updater` (штатные `gup.xml` и др.
рядом) проходит: скачивание по HTTP, проверка SHA-256, распаковка — для x86/x64.

### Корневая причина EACCES в %TEMP% (важно для будущих GUI-тестов)

Свежесобранный exe с образом внутри workspace (например, trace-сборка GUP)
получает EACCES (errno 13) на запись в `%TEMP%` при запуске через job-object
DSH-сессии — даже под x86 cmd и при запуске вне job-object. Копия того же exe
в `C:\Temp` пишет в `%TEMP%` без ошибок. **Вывод: для живых GUI-тестов N++
и GUP нужно стадировать фикстуры в `C:\Temp` и запускать их оттуда**, а не из
workspace.

### Живые GUI-сценарии через Plugins Admin (4/4 PASS)

Фикстуры — staged-копии portable N++ 8.9.9.1 в `C:\Temp\manual-x64` и
`C:\Temp\manual-x86`, с нашими trace-сборками GUP (`build/plugins-admin/
wingup/vcproj/{x64}/Debug/GUP.exe`, пишут `updater/mdn-trace.txt`) и патченным
`plugins/Config/nppPluginList.json` (repository → `http://127.0.0.1:8765/...`,
сервер — python SimpleHTTPServer из `build/plugins-admin/mdn-live`).

| Сценарий | Фикстура | Результат |
|---|---|---|
| Install: Available → check → Install → confirm exit → GUP → рестарт → меню | `C:\Temp\manual-x64` | **PASS** |
| Install (тот же флоу) | `C:\Temp\manual-x86` | **PASS** |
| Uninstall: Installed → check → Remove → confirm exit → GUP → рестарт → меню пусто | `C:\Temp\manual-x64` | **PASS** |
| Uninstall (тот же флоу) | `C:\Temp\manual-x86` | **PASS** |

GUP-трейс install (обе архитектуры): `entry → install 3 → open 0 → curl 0 →
HTTP 200 → download and hash 1 → decompress 1 → restart → returned 0`.
После install: 7 файлов плагина на месте, пункт `MarkdownNative` в меню
Плагины. После uninstall: папка `plugins/MarkdownNative` удалена, меню пусто,
N++ перезапущен.

Инструменты (в `build/plugins-admin/`, не для коммита — диагностические):

- `gui_probe_x64.py` — чтение строк LV через remote LVITEM64 (x86-вариант:
  `gui_probe_x86.py` c `list_rows32`);
- `gui_shot.py` — PrintWindow-скриншот окна в PNG (пиксельный анализ полосы
  табов PA);
- `mdn-live/manual64_flow_staged.py`, `mdn-live/manual86_flow_staged.py`,
  `mdn-live/uninstall_flow_staged.py` — полные флоу;
- `mdn-live/read_tabs.py`, `mdn-live/tab_scan.py` — разбор табов PA.

Особенности PA, учтённые в скриптах:

- PA **помнит последнюю вкладку**; при открытии может показать не Available.
- Табы переключаются мышью по пиксельным координатам полосы табов
  (x≈40 — Available, x≈142 — Installed от левого края окна PA, y≈46);
  TCM_*-сообщения из другого процесса не работают.
- LV **пересоздаётся** при смене табы — hwnd нужно искать заново.
- Установленные плагины **скрываются** из Available (248 → 247 строк).

### Ручная проверка превью в основном N++ (Program Files)

Проверка «живьём» после деплоя Release 0.6.11 в основной N++ была выполнена
ранее (см. CHANGELOG): превью рендерит, тёмная тема, scroll sync — OK.

## Дальнейшие действия

1. Закоммитить незакоммиченные изменения: `CMakeLists.txt` +
   `cmake/package.cmake` (например, `fix(packaging): harden Plugins Admin
   archive validation`) и документационный коммит `AGENTS.md` +
   `docs/HANDOFF.md` (файл добавить в индекс — сейчас он в `.gitignore`?
   проверить `git status`).
2. При необходимости обновить `docs/CHANGELOG.md` (строка о полной GUI-
   валидации Plugins Admin x64/x86 install+uninstall).
3. Убрать диагностические артефакты из workspace перед коммитом
   (`build/plugins-admin/**` не трекается — проверить).
4. Релиз: загрузить ZIP на GitHub Releases по описанию в репозитории
   `aaronnitmik/markdown_native` (URL уже в nppPluginList.json).

## Полезные команды

```powershell
git status --short
git diff
ctest --preset win-x64-debug --output-on-failure
ctest --preset win-x86-debug --output-on-failure
cmake --build --preset win-x64-release --target package
cmake --build --preset win-x86-release --target package
```
