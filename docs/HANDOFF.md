# Handoff: MarkdownNative 0.6.11 validation

Дата последнего обновления: 2026-12-27 13:41 (Europe/Moscow).
Этот файл — краткая точка восстановления состояния для продолжения работы
после потери контекста.

## Текущее состояние Git

- Ветка: `main`, запушен в origin (HEAD `18fc6d8`).
- Незакоммиченных изменений нет (кроме `AGENTS.md` в `.gitignore` и
  диагностических скриптов в `build/plugins-admin/`, не для коммита).
- `18fc6d8` `docs: add backlog with 0.7.0 plan and market analysis` —
  создан `docs/BACKLOG.md`: P0 = шрифт/масштаб/кнопки превью (требование
  владельца), P1 = приоритизированный анализ рынка (Typora issues, N++ core
  issues, PR конкурентов в nppPluginList).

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

1. ~~Закоммитить незакоммиченные изменения~~ — сделано:
   - `8282d6f` `fix(packaging): harden Plugins Admin archive validation`
   - `ca3db96` `docs: add handoff journal with 0.6.11 validation status`
   - `83854f4` `docs: record Plugins Admin validation in 0.6.11 changelog`
   - всё запушено в `origin/main`.
2. ~~Загрузить ZIP в GitHub Releases~~ — сделано (2026-12-27):
   - токен из Windows Credential Manager (учётка `jackofallbrakes` = `aaronnitmik`, owner-доступ);
   - старые ассеты релиза v0.6.11 удалены, залиты свежие release-сборки:
     x64 `583a97e5c117e2ce9157eaf8d416294911c1bc2399b88657805ba3a03f065d91`,
     x86 `57c38504d942867978ce1fd6364de80d4ce89b83b58d8e3ea495f33ecadc0ae9`
     (скачаны обратно с GitHub и сверены по SHA-256);
   - форк `aaronnitmik/nppPluginList` (ветка `add-markdownnative`, PR
     notepad-plus-plus/nppPluginList#1356) обновлён коммитом `d972725`
     «Update MarkdownNative 0.6.11 package hashes» — id в `src/pl.x64.json` /
     `src/pl.x86.json` теперь соответствуют залитым ассетам (бинарная замена
     байтов, дифф ровно 1 строка на файл);
   - в PR оставлен комментарий о причинах обновления хэшей:
     https://github.com/notepad-plus-plus/nppPluginList/pull/1356#issuecomment-8118094138
3. Ожидать ревью/мерж PR 1356 в upstream (notepad-plus-plus/nppPluginList).
   Инструменты: `build/plugins-admin/mdn-live/update_release_assets.ps1`,
   `patch_pl_hashes.py`, `check_pr1356.ps1` (диагностические, не коммитить).
   Периодическая автоматическая проверка статуса PR НЕ нужна (явное решение
   владельца, 2026-12-27).
4. Следующая версия 0.7.0 — работа по `docs/BACKLOG.md`: P0-пункты (шрифт,
   масштаб, кнопки) и далее P1 в порядке приоритета.

## Полезные команды

```powershell
git status --short
git diff
ctest --preset win-x64-debug --output-on-failure
ctest --preset win-x86-debug --output-on-failure
cmake --build --preset win-x64-release --target package
cmake --build --preset win-x86-release --target package
```
