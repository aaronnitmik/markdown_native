# Handoff: MarkdownNative 0.7.0 (audit fixes in progress)

Дата последнего обновления: 2026-12-29 13:23 (Europe/Moscow).
Этот файл — краткая точка восстановления состояния для продолжения работы
после потери контекста. Читай его вместе с AGENTS.md до начала действий.

## §10 полный layout панели (2026-12-29, НЕЗАКОММИЧЕНО)

Реализован полный §10 «как StackEdit» (утверждено владельцем). Изменённые
файлы: НОВЫЕ `src/render/icons.{h,cpp}` (GDI+ векторные иконки 8 шт,
24×24 design-grid, stroke 1.8, `createToolbarIcon` — HICON через
CreateDIBSection+CreateIconIndirect для тулбара N++), `src/render/button_bar.cpp`
(ButtonSpec теперь несёт IconId; paint: hairline #d8d8d8/#3a3a3a, accent
#3a6ea5/#6ca0e8, accentSoft #e1eaf4/#2e3f59, accentSoft2 hover-on-active,
pressed поверх; векторные иконки с fallback на глифы при недоступном GDI+),
`preview/src/ui/index.html` (база 18px + адаптив 17/16 на 1100/950px,
заголовки h1 2em / h2 1.5em / h3 1.17em / h4-6 600, p margin .55em),
`src/render/status_bar.cpp` (WM_PAINT: CreateFontW Segoe UI 12px DPI-scaled
вместо stock font), `src/render/content_pipeline.cpp` (поллинг
SCI_GETSELECTIONSTART/END/CURRENTPOS в 16ms timerProc → updateMarkdownStats
при изменении — каретка не даёт SCN_MODIFIED), `src/render/toc_panel.cpp`
(косметика тернарника), `src/main/plugin.cpp` (NPPN_TBMODIFICATION →
NPPM_ADDTOOLBARICON_FORDARKMODE, light+dark HICON, DestroyIcon после
nppSend; +include icons.h, utils/dpi.h), `CMakeLists.txt` (+icons.cpp,
+gdiplus link), `docs/CHANGELOG.md` (Unreleased).

Проверки: все 4 пресета BUILD OK без предупреждений; ctest 194/194
(x64-debug; входил в полный прогон). ВАЖНО: VS-генератор мультиконфиг —
`cmake --build build/win-x64-release` строит ДЕФОЛТ (Debug); для Release
нужен `--config Release`. Деплой Program Files выполнен (UAC, хэши
сверены: A69AF437…B64A14). Живая проверка: геометрия панели по
EnumChildWindows — ButtonBar 26px слева (3654..3680), WebView 579px,
TocPanel 220px справа (4259..4479), StatusBar 20px снизу; фон бара #F3F3F3
(токен), активные ячейки accentSoft #E1EAF4 (PanelToggle/ScrollSync/
StatusBar/Toc = INI), иконки рисуются (stroke #3586CE у активной).
Бюджет §2 на документе 100 КБ (765 секций): клавиатурный путь
renderMs=0 rttMs=27 (≤100 ✓); первичный парс 100КБ = 111ms (instantPreview,
вне бюджета клавиатуры). TOC 766 заголовков, toc:6 headings на тестовом.

Осталось: (1) коммит; (2) кросс-ревью иконок/цветов (Flash-1017/Ergo
не запускались в этом проходе); (3) x86 живая проверка; (4) полный ручной
чек-лист; (5) /analyze.

## Разбор ревью m14080 «review2-flash» (2026-12-29, НЕЗАКОММИЧЕНО)

Полный проход по замечаниям ревью (P0/P1/P2). Все фиксы собраны, проверены
и задеплоены; детали контекста — в сжатых блоках b195–b200 этой сессии.

Изменённые файлы (сводно): `src/render/button_bar.{h,cpp}` (клавиатурная
доступность, DPICHANGED, GDI-кэш в paint, аккумуляция wheel-дельт,
tooltip-имена = имена пунктов меню), `src/render/toc_panel.{h,cpp}`
(wheel-аккумуляция, удалён пустой `retargetTocSourceLines`),
`src/render/reader_window.cpp` (DPI-скейл минимума 320x240, include dpi.h),
`src/render/webview2_controller.cpp` + `section_split.cpp` +
`html_to_markdown.cpp` + `table_format.cpp` + `settings_store.cpp` +
`str.cpp` + `url_safety.cpp` + `external_launch.cpp` +
`content_pipeline.cpp` (строки >100 колонок, 19 мест).

Проверки: x64-debug/x64-release/x86-debug/x86-release — BUILD OK без
предупреждений; ctest 194/194 (x64-debug и x86-debug). Деплой Release
в Program Files (UAC-диалог показан и принят; прямой Copy-Item даёт
Access denied). Живая проверка: см. Unreleased в CHANGELOG — бюджет
renderMs=8 rttMs=9, инкрементальная печать renderMs=1, GDI/USER стабильны
(330→335→333 за серию скроллов и печати). Пиксельная верификация превью
через PrintWindow НЕВОЗМОЖНА для WebView2 (GPU-композитинг): подтверждение
рендера — лог sectionsChanged + высоты секций; окно
Chrome_RenderWidgetHostHWND живо и видно.

Осталось: (1) коммит правок ревью; (2) x86-живая проверка (сборка+ctest
зелёные); (3) /analyze не запускался; (4) полный ручной чек-лист
docs/checklists/manual.md.

## Текущее состояние Git

- Ветка: `main`, HEAD `266c049` (2026-12-28, запушен в origin).
- Рабочее дерево: НЕЗАКОММИЧЕНЫ правки smooth scrolling + strict UTF-8
  gate (см. «Smooth scrolling + UTF-8 валидация» ниже) и этот апдейт
  HANDOFF. Новых зависимостей нет.

## Smooth scrolling + UTF-8 валидация (2026-12-29, НЕЗАКОММИЧЕНО)

Две фичи в рабочем дереве (сборка и деплой выполнены, живая проверка OK):

1. **Smooth wheel scrolling в превью** (меню *Plugins → MarkdownNative →
   Smooth Scrolling*, default on): Chromium-свитч `--enable-smooth-scrolling`
   через WebView2 environment options. Свитчи фиксируются при создании
   environment, поэтому toggle перезапускает webview на месте (панель
   сохраняет docking state, документ перерендеривается автоматически).
   Контракт scroll-sync (§5: мгновенный `window.scrollTo` + анимация
   только от пользовательского wheel) не меняется.
   - Новый файл `src/render/smooth_scrolling.cpp` — чистая функция
     `browserArgumentsForSmoothScrolling` (без WebView2), включена и в
     `mdn_core`, и в `MarkdownNative` (CMake), чтобы LNK2019 в mdn_tests
     не возникал.
2. **Strict UTF-8 gate**: буфер с невалидными UTF-8 последовательностями
   (raw bytes в 65001-буфере) больше не доходит до превью. Ленивый
   `utf8ToWide` давал U+FFFD (3 байта) на каждый битый байт — все
   протокольные оффсеты уплывали на 2 байта/байт, клик по чекбоксу
   task-list правил НЕВЕРНЫЙ маркер (проверено живьём: клик по первому
   чекбоксу переключал второй). Теперь `utils::isValidUtf8` (общий с
   paste-командой) гейтит пайплайн и показывает encoding-notice; raw
   bytes «Paste as Markdown» тоже гейтятся.
   - `preview/src/main.js`: редактирование «вживую» проверено — но
     см. ниже замечание про ограничение модели (main.js — не core).

Сборка: ВСЕ 4 пресета (win-{x64,x86}-{debug,release}) зелёные, без
предупреждений. ctest 194/194 в каждом (включая новые
`SmoothScrolling.SettingDefaultsToOn`, `SmoothScrolling.BrowserArgumentsMapping`,
`SmoothScrolling.IniRoundTrip`, strict-UTF-8 тесты в test_str.cpp).

Деплой в Program Files (0.6.11.0 = .rc/CHANGELOG, расхождений нет) через
`Start-Process -Verb RunAs` (UAC подтверждён владельцем; прямой Copy-Item
даёт Access denied — BUILTIN\Users = ReadAndExecute). Бандл: boot.js
1439 / index.html 5127 / mdn-preview.js 174806 байт.

Живая проверка (N++ PID 71856, -nosession, Invoke-CimMethod):
- Лог: loader loaded → panel created → pipeline started → page ready →
  sectionsChanged; ошибок нет.
- `build\smoke_smooth.md` (# Smoke + 2 task + bold/italic):
  sectionsChanged height=193, TOC slug=smoke, WYSIWYG budget renderMs=8
  rttMs=8 — внутри ≤100 мс.
- Интерактивный клик по чекбоксу task-list: `taskToggle: marker at byte
  26 -> [ ]` в логе 00:25:44 (M4-путь работает end-to-end).
- Пиксельная проверка `build\panel_smoke.png` (PrintWindow панели,
  825x887): строки текста на местах заголовка (y=72–87) и списка
  (y=223–231), фон светлый; панель visible, WebView2-окна живы.
- Хендлы стабильны (565→562 за 5 с), утечек не видно.

НЕ проверено живьём: (1) UI-клик toggle Smooth Scrolling (рестарт
webview на месте — требуется человек: панель сохраняет позицию докинга и
перерисовывает документ); (2) x86-живая проверка (сборка+ctest зелёные);
(3) полный ручной чек-лист docs/checklists/manual.md.

Замечание по модели: этот заголовок — в `preview/src/main.js`. После
устранения mojibake-бага был добавлен «правильный» интерфейсный текст в
main.js (encoding-notice), но ЭТОТ конкретный заметка о «main.js — не
core» — в CHANGELOG под Unreleased задокументирована как «encoding
notice»; живая проверка невалидного UTF-8 буфера не выполнялась (нет
проверяемого кейса под рукой; гейт покрыт unit-тестами test_str.cpp).



- **boot.js был orphaned** (коммит `2940a5d`, запушен): index.html грузит
  его, но файл жил только в gitignored resources/preview/ — esbuild его
  не генерит → чистый клон = сломанный бандл. Теперь tracked (whitelist в
  .gitignore рядом с index.html), байты хеш-сверены с установленными
  копиями в Program Files и .npp-portable.
- Удалены: build/{asjson_probe,ci-probe-debug,paste-md2-probe,
  review-069-1223} (106 МБ), vc140.pdb, crashdumps/ (2.8 ГБ дампов
  GUP-исследования), build/plugins-admin/ (1.43 ГБ), acl-recovery/.
- ctest 169/169 после очистки; build/ теперь 426 МБ (только пресеты).
- Осознанно оставлены: AGENTS.md (локальный системный промт, отдельное
  gitignore-правило), resources/preview/mdn-preview.js (генерится
  esbuild), .npp-portable/ (тестовая установка).

## Удалённые диагностические директории

- `build/plugins-admin/` (1.43 ГБ: исходники N++, тесты PluginsAdmin,
  repack-0.6.11) — удалён 2026-12-28 по решению владельца; gitignored,
  пересоздаётся при необходимости повторных исследований.
- `crashdumps/` (2.8 ГБ дампов GUP-исследования 26-27.12), `acl-recovery/`
  (11 КБ) — удалены там же.

## Закрыто: «превью рендерится как голый HTML» (2026-12-28 03:38)

Симптом: после перезапуска N++ (03:27) превью отображалось как нестилизованный
HTML (белый фон, браузерные шрифты); редактор выглядел нормально.

- Корень: коммит 00f37c0 добавил в resources/preview/index.html CSP-мету
  (backlog P1.10) со `style-src 'self'` БЕЗ `'unsafe-inline'` — она молча
  блокирует инлайн `<style>`-элемент самой страницы (весь набор токенов
  StackEdit: фон #f3f3f3, шрифты, таблицы, код-блоки, статус-бар) и style-
  атрибуты выравнивания td/th из санитайзера. Проявилось только после
  деплоя бандла в Program Files (~02:00) и перезапуска N++ (03:27).
- Диагностика: headless Edge `--screenshot` на копии страницы — с CSP фон
  белый (255,255,255), без CSP-меты #f3f3f3 (243,243,243); пиксели
  проверены System.Drawing.
- Фикс (коммит `ce556df`, запушен): `style-src 'self' 'unsafe-inline'` —
  CSS не исполняет скрипты, script-src-локдаун не тронут. Регрессия:
  `preview/test/csp_policy.test.js` (3 теста: script-src без unsafe-inline,
  style-src с unsafe-inline, network/frames/objects = 'none'), в ctest как
  `preview_csp_policy_js` — итог 170/170.
- Деплой: Program Files и .npp-portable (hash сверен, 516810C7…).
  Для применения нужен перезапуск N++ (страница host кэшируется в
  работающем WebView2). ПОДТВЕРЖДЕНО ЖИВЬЁМ: после перезапуска N++ владелец
  подтвердил возврат стиля (03:41).

## Закрыто: «молчаливый превью» на task-документах (2026-12-28)


Симптом: превью не показывало НИЧЕГО на файлах с task-списками; в логе
`sectionsChanged` не приходил; ctest зелёный.

- Корень: `preview/src/core/tasklist.js` — core-рула markdown-it читала
  несуществующую переменную `env` (в core-руле доступен только `state`;
  render-env — это `state.env`). Рендер любой секции с task-списком кидал
  `env is not defined`, pipeline молчал. Golden-тесты не ловили (кейсы без
  task-list).
- Фикс: счётчик ординалов на `state.env` (коммент `// MDN: bugfix`);
  регрессия — `preview/test/cases/tasklist.md` + golden для 4 пресетов.
- Live-проверено (Release 0.6.11.0-сборка в Program Files после коммита):
  `sectionsChanged` приходит, `renderMs=10 rttMs=10` (бюджет ≤100 мс),
  клик по чекбоксу → `taskToggle{offset:177}` → `marker at byte 177 ->
  [x]` → повторный рендер (M4 end-to-end).
- Транспорт host→page: `PostWebMessageAsString` + JSON.parse
  (`decodeHostMessage` принимает строки и объекты).

## Деплой в основной N++

Выполнен 2026-12-28 01:30 (после подтверждения UAC владельцем):
Release DLL + свежий preview-бандл в
`C:\Program Files\Notepad++\plugins\MarkdownNative\`. Живая проверка
после деплоя: рендер работает, никаких клик-проб (инструментация удалена
до деплоя).

### Загадка AsJson — РЕШЕНА (2026-12-28 03:00)

`PostWebMessageAsJson` **никогда не был сломан**. «Молчание» создали два
независимых бага, а смена транспорта на AsString совпала с их фиксами
(ложная атрибуция):

1. **Гонка about:blank** (webview2_controller.cpp, audit fix #2):
   первый NavigationCompleted (about:blank) считался готовностью страницы,
   flush уходил в пустую страницу → превью навсегда пустое. Исправлено
   navigationId-гейтом ДО перевода транспорта. В логе 28.12 00:42-00:46
   видна сигнатура: «page ready» через 24 мс после создания контроллера.
2. **env-баг tasklist.js** (закрыт ранее): все посты 00:49-01:09 —
   task-list документ (308 байт), молчал из-за ReferenceError.

Доказательства: (а) лог 19-23.12 — чистая AsJson-эра, 235 успешных
sectionsChanged включая документы 58 КБ; (б) живая A/B-проба на том же
runtime/loader/SDK/бандле: AsJson возвращает S_OK, объект доставляется,
бандл отвечает; (в) после восстановления AsJson — portable и Program Files
живьём: sectionsChanged, renderMs=9-10.

**AsJson восстановлен** (транспорт по спецификации §12), HRESULT теперь
проверяется и логируется (при невалидном JSON AsJson тихо возвращает
E_INVALIDARG — раньше бы это исчезло бесследно). JS-приёмник
(decodeHostMessage) принимает обе формы — AsString остался совместимым.

Побочный вывод: INI-файл с BOM и дублирующимися секциями ломал чтение
настроек (GetPrivateProfileIntW читает ПЕРВУЮ секцию [Settings] —
LogEnabled=0 из дубля маскировал log). UTF-8 BOM в INI недопустим.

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

## Текущая работа: 0.7.0 — фиксы по двум аудитам (рабочее дерево, 2026-12-28)

Раздел дополняется по мере выполнения; общий статус рабочего дерева —
`git status --short`. Фиксы применяются в порядке: XSS → WebView2 race →
taskToggle (M4) → якоря/дубликаты id → прочие средние.

### Аудит-фикс Fix 1: taskToggle bounds (сделано, 2026-12-28 09:03)

- `src/render/task_toggle.cpp` — `isValidTaskMarkerRange(offset, length)`:
  предикат `offset <= length && length - offset >= 3` вместо `offset + 2 >
  length` (переполнение при `offset = UINT64_MAX-1`: `offset + 2` → 0);
  `isTaskMarkerTriple(text)` — грамматика `[ ]`/`[x]`/`[X]`.
- `src/render/task_toggle_command.cpp` — `applyTaskToggle` читает байты
  маркера только после проверки диапазона; no-op при already-in-target-state
  (замена `[X]`+`checked=true` отклоняется, `replacement = checked ? 'x' :
  ' '`); `flippedMarkerState` удалён из решающего пути (стал мёртвым кодом).
- `tests/cpp/test_task_toggle.cpp` — `OverflowProofRangeCheck` (UINT64_MAX
  и границы) и `TripleByteGrammar` (грамматика маркера).
- Проверено: build x64-debug чистый (/W4), ctest 172/172; ревью Ergo
  (review-ergo-1) — APPROVE; ревью Flash подтвердило закрытие переполнения.

### Аудит-фикс Fix 2: async-init failure + гонка init-pending (сделано, 2026-12-28 09:07)

Закрывает Ergo P0-2 (молчаливая пустая панель при сбое асинхронной
инициализации WebView2), гонку `g_environmentInitPending` (Flash) и
Flash P2-4 (`g_pageReady` не сбрасывался при `contentPipelineStop`).

- `src/render/webview2_controller.cpp`:
  - сброс `g_environmentInitPending` перенесён ПОСЛЕ generation-проверки в
    `EnvironmentCompletedHandler::Invoke` (раньше второй init мог запустить
    дублирующее environment — два контроллера на один HWND, утечка);
  - ошибки env-completion / controller-completion / `get_CoreWebView2`
    == null теперь вызывают `notifyInitFailed(reason)` (не только лог);
  - новый `ProcessFailed`-обработчик: сбой ДО загрузки host-страницы →
    `notifyInitFailed`; ПОСЛЕ — только лог (init не дестроит работающее
    превью);
  - `g_webviewReadyGlobal` (true в `webview2PageReady`, false в
    `destroyWebview2`), `notifyInitFailed` с try/catch (COM-колбэк).
- `src/render/webview2_controller.h` — новый экспорт
  `setWebview2InitFailedCallback(onFailed)`.
- `src/render/preview_panel.cpp`:
  - `kWebviewInitFailedMsg = WM_APP + 0x52`; `g_initFailReason`;
  - `tryInitWebview2` регистрирует колбэк (пишет reason, `PostMessageW` на
    панель; без панели — лог), очищает reason перед новой попыткой;
  - `WM_PAINT` fallback показывает reason вместо generic-текста;
  - обработчик сообщения сбрасывает `g_webviewReady`/`g_pageReady`,
    `InvalidateRect`; `WM_DESTROY` чистит reason.
- `src/render/content_pipeline.cpp` — `contentPipelineStop` сбрасывает
  `g_pageReady = false` (повторное открытие панели: первый push не должен
  уходить в полуготовый webview).
- Проверено: build x64-debug чистый, ctest 172/172; отправлено на ревью
  обоим моделям (review-ergo-2, review-flash-2).

### Аудит-фикс Fix 3: taskToggle offset из markdown-it (сделано, 2026-12-28 09:11)

Закрывает Ergo P1-1: re-scan regex `TASK_MARKER_RE` на клике расходился с
markdown-it (blockquote-таски терялись, `[ ]` внутри fenced code считался
маркером) — расхождение = правка НЕ ТОГО символа в исходнике.

- `preview/src/core/tasklist.js`:
  - новый экспорт `utf16LengthToBytes(text, utf16Length)`;
  - core-рула строит `srcLines` + `lineByteStarts` (кумулятивные UTF-8
    байты) из `state.src`; для каждого task-item вычисляет
    `mdnTaskByteOffset` = `mdnSectionStart + lineByteStarts[map[0]] +
    utf16LengthToBytes(lineText, markerColumn)` — АБСОЛЮТНЫЙ документный
    байтовый оффсет '[' маркера;
  - renderer эмитит `data-mdn-task-offset` рядом с index/marked.
- `preview/src/main.js`: `TASK_MARKER_RE` и `nthTaskMarkerByteOffset`
  УДАЛЕНЫ; `routeTaskClick` читает `data-mdn-task-offset` напрямую (lookup
  секции сохранён как гейт актуальности DOM).
- `preview/src/core/html_sanitizer.js`: `data-mdn-task-offset` в
  ALLOWED_ATTRS (иначе санитайзер вырезал бы атрибут до клика).
- `preview/test/task_toggle.test.js`: переписан на рендер через реальный
  markdown-it + applyTasklist (8 тестов: ASCII-точность, sectionStart-сдвиг,
  кириллица byte-exact, emoji 4 байта, fenced НЕ маркер, blockquote НАЙДЕН,
  indented, paragraph-mention).
- Golden: `preview/test/golden/{default,gfm}/tasklist.md.html` (+8 строк,
  только tasklist-кейсы).
- Проверено: `npm test` 47/47; `npm run build` OK; живой smoke: документ
  с fence/blockquote/кириллицей/ordered/nested → 3 чекбокса, оффсеты
  46/74/100 совпали с реальными байтовыми позициями '[' (независимый
  подсчёт); C++ не менялся (ctest не затронут). Отправлено на ревью
  review-ergo-3 / review-flash-3.

### Аудит-фикс Fix 4 (мини): api.js protocol drift — renderError (сделано, 2026-12-28 09:15)

- `preview/src/main.js` отправлял `renderError` inline-объектом мимо схемы
  (`api.js` — «единственный источник правды» по §12, но типа не знал).
  Fix: `coreMessages.renderError(message)` добавлен в `preview/src/api.js`
  (+ заголовочный комментарий), main.js использует билдер
  (`JSON.stringify(coreMessages.renderError(...))`). Остальные 5 вызовов
  main.js уже шли через билдеры — inline-`stringify({…})` больше нет (0).
- Проверено: `npm test` 47/47, `npm run build` OK (168.5kb).

### Сверка очереди фиксов с кодом (2026-12-28 09:14)

Из списка «Дальнейшие действия» HANDOFF п.2 уже сделаны в предыдущих
сессиях и закоммичены (00f37c0 и ранее): тёмная тема при раннем
`setTheme` (`previewPanelOnPageReady` ресендит dark, preview_panel.cpp:497),
гейт `NPPN_FILESAVED` (`featureActiveForActiveBufferPublic`), stale
large-notice (`g_largeNoticeSent` сбрасывается при смене буфера,
content_pipeline.cpp:122), `toFileUri` percent-кодирование
(`# % ? ` [ ] { } ^`, webview2_controller.cpp:114), SCN_MODIFIED-фильтр
активной панели (plugin.cpp:594), `.MD`-регистр (`endsWithAscii`
case-insensitive, str.cpp:72), restyle-лимит 2 МБ (editor_highlight.cpp:398),
`NPPN_LANGCHANGED`-release подсветки (plugin.cpp:552). Остаток очереди —
по результатам ревью Fix 2/3 и следующим находкам аудита.

### Ревью Fix 2 (Ergo, review-ergo-2) — REQUEST CHANGES → правка внесена (2026-12-28 09:18)

- Замечание ревью: fallback-текст обещал «The preview will retry on the
  next panel toggle», но retry не был подключён — `showPanel(true)` не
  вызывал переинициализацию; после pre-boot `ProcessFailed` оставался
  `g_webview != nullptr`, и ранний guard `initWebview2` вообще блокировал
  повтор.
- Правка: `showPanel(true)` при `!g_webviewReady` теперь вызывает
  `destroyWebview2()` (bump lifecycle-generation — stale-комплешины
  игнорируются) + `tryInitWebview2()` + `InvalidateRect`
  (preview_panel.cpp showPanel).
- Попутно: убрана blank line at EOF в task_toggle_command.cpp (замечание
  `git diff --check` из того же ревью).
- Проверено: build x64-debug чистый, ctest 172/172, `git diff --check`
  чист (только стандартные CRLF-предупреждения).
- Ждём: review-flash-2, review-ergo-3, review-flash-3.

### Ревью Fix 1 (Flash, review-flash-1) — APPROVE + follow-up (2026-12-28 09:23)

- Вердикт APPROVE: переполнение устранено, три байта проверяются,
  already-in-target-state корректен, регрессий нет. Follow-up замечания
  закрыты сразу:
  - `flippedMarkerState` (мёртвый код) удалён; заменён чистой функцией
    `taskToggleShouldApply(open, state, close, checked)` (объявлена в
    task_toggle_command.h, определена в task_toggle_command.cpp):
    валидная тройка + сравнение СОСТОЯНИЯ (`done != checked`), не байта —
    `[X]`+checked=true теперь честный no-op (замечания Flash п.1/п.4);
  - лог при already-in-target-state разделён («or already in target
    state») — п.3;
  - тесты: `TaskToggleApply.ShouldApplyDecisionTable` (таблица 6 кейсов
    + не-ASCII байты) и `isValidTaskMarkerRange(kMax, kMax)` — п. «упущено»;
  - blank-at-EOF уже был убран ранее.
- Сборочная инфраструктура: task_toggle_command.cpp добавлен в mdn_tests
  через `target_sources` + новый `tests/cpp/test_npp_stubs.cpp`
  (стабы `npp::isMarkdownBuffer`/`activeScintilla` — тестируется только
  чистая логика, SCI-путь покрыт ручным чек-листом);
  `target_include_directories(mdn_core PUBLIC ${MDN_NPP_INCLUDE_DIR})`.
- Удалён мусор `preview/tmp_final_probe.mjs` (untracked проба прошлой
  сессии).
- Проверено: x64-debug, x64-release, x86-release — все чистые,
  **ctest 173/173** в каждом (новый тест добавился).
- Остаточный риск (зафиксирован, не блокирует): stale-оффсет, попавший
  ровно на литеральную тройку `[ ]` в прозе/code-fence, отфлипнет байт
  состояния — C++ не проверяет контекст списка; после Fix 3 JS шлёт
  оффсеты из markdown-it, так что окно сужается до race «клик vs правка».

### Ревью Fix 3 (Ergo, review-ergo-3) — REQUEST CHANGES → оба блокера закрыты (2026-12-28 09:31)

Блокеры ревью (воспроизведены до правки: inline-bold offset 15, CRLF
`[2,10]` вместо `[2,11]`):

1. **Inline-разметка сразу после маркера ломала markerColumn** —
   `firstChild.content` это только первый TEXT-токен; при `- [ ] **bold** x`
   он пуст, формула «длина строки − остаток» указывала в середину строки
   (вплоть до ВТОРИЧНОГО `[ ]` — исходный класс бага P1-1).
   Fix: маркерная колонка теперь выводится ТОЛЬКО из префикса строки
   item'а (регекс `/^(\s*(?:>[ \t>]*)?(?:[-*+]|\d+[.)])[ \t]+)\[([ xX])\]/`
   на сырой строке; колонка = match[0].length − 3). При несовпадении
   (lazy continuation) атрибут `data-mdn-task-offset` НЕ эмитится вовсе.
2. **CRLF**: `state.src` нормализован (`\r\n`→`\n`), `lineByteStarts`
   считал байты нормализованного текста → систематический сдвиг.
   Fix: `renderSection` передаёт в env сырой текст секции
   (`mdnSectionText`), tasklist.js строит строки/байты из него.
3. `routeTaskClick`: `Number(null)===0` — явная проверка
   `rawOffset === null` перед конверсией (обещанный warning реально
   работает).
4. Устаревшие комментарии (ordinal re-scan, TASK_MARKER_RE) вычищены.
- Тесты: +7 новых (inline-разметка 11 кейсов, secondary-trap 3 кейса с
  проверкой байта `Buffer.from(...)[offset] === '['`, CRLF 3 кейса,
  nested, escaped marker) — preview/test/task_toggle.test.js,
  **npm test 54/54**; golden не изменился (оффсеты в tasklist.md.html
  совпали); bundle пересобран; ctest 173/173.
- Отправлено на повторное ревью review-ergo-3 (финальный вердикт) —
  жду ответа. review-flash-3 ещё работает.

### Ревью Fix 3: повторное ревью Ergo — **APPROVE** (2026-12-28 09:33)

review-ergo-3 подтвердил закрытие обоих блокеров одним словом APPROVE.
Fix 3 закрыт по ревью (Flash-ревью ещё в работе).

### Аудит-фикс Fix 5: не-UTF-8 буферы (сделано, 2026-12-28 10:02)

Проблема аудита: `readDocumentText` отправлял в превью сырые байты буфера;
при ANSI-кодировке файла (Encoding-диалог N++) не-ASCII отображался
моджибейком. Молчаливая конвертация НЕ вариант: все оффсеты протокола
(секции, taskToggle, selectionMapped) — в координатах исходника, а
конвертация меняет байтовую длину → чекбокс-клик правил бы не тот символ.

- `src/render/content_pipeline.cpp` — `readDocumentText` возвращает
  пустую строку для буферов с `SCI_GETCODEPAGE != SC_CP_UTF8`;
  `pushTextToPreview` показывает панель-нотис «convert to UTF-8»
  (один раз на буфер, `g_lastEncodingNoticeBufferId`), в лог INFO.
- `src/utils/str.{h,cpp}` — новый общий `codePageToUtf8(bytes, codePage,
  out)` (UTF-16-мостик; CP_UTF8 — passthrough; пустой вход — true).
- `src/edit/paste_command.cpp` — локальная копия конвертера удалена,
  врапер поверх `utils::codePageToUtf8` (+ строгая UTF-8-валидация на
  CP_UTF8-пути, как было).
- `tests/cpp/test_str.cpp` — +4 теста (кириллица 1251 → «Привет»,
  пустой вход, невалидная кодовая страница, UTF-8 passthrough).
- Проверено: x64-debug, x64-release, x86-release — **ctest 177/177**,
  предупреждений нет.

### Fix 5: блокеры review-ergo-5 закрыты (сделано, 2026-12-28 11:22)

Разбор ревью review-ergo-5 по Fix 5 (ANSI-кодировки).

- **Блокер 1 (невалидный JSON нотиса)**. Старая рукописная строка
  `setContent` с `\n`/`\u2192` внутри C++-литерала давала неверный JSON
  (и `sections:[]` терял текст). Сборка нотиса вынесена в свободную
  тестируемую функцию: новый `src/render/show_notice.{h,cpp}` —
  `jsonEscape` (перенесён из `content_pipeline.cpp`, экранирует `"` `\`
  и control-байты, не-ASCII пропускает как UTF-8), `buildShowNoticeJson(text,
  kind)`, `encodingNoticeText()` (текст «This document is not UTF-8 encoded.
  The preview requires UTF-8 … Convert: Encoding → Convert to UTF-8, then
  save.»), `buildEncodingNoticeJson()`. `content_pipeline.cpp` шлёт
  `{"type":"showNotice","v":1,"text":…,"kind":"encoding"}`; `\n` в JSON —
  экранированные `\\n`, стрелка `→` — валидный UTF-8 в JSON-строке
  (PostWebMessageAsJson принимает, `wideToUtf8`/`utf8ToWide` её сохраняют).
- **Блокер 2 (`sections:[]` не рендерится)**. Введён отдельный
  notice-канал протокола: `preview/src/api.js` — `hostMessages.showNotice
  (text, kind) = {type:'showNotice', v:1, text, kind}` + шапка-комментарий
  (C++→JS). `preview/src/main.js` — обработчик `showNotice`: `renderEpoch++`,
  отмена pending/debounced рендера и `debouncedEmitSections`, очистка
  `sectionsState`/`lastContent`/DOM, вставка одного `div.mdn-notice`
  (`textContent`, `data-mdn-notice-kind`), **без** `sectionsChanged`/
  статистики; scroll-sync не тронут. `runRender` снимает notice при
  следующем `setContent` и сверяет epoch в `.then` (in-flight рендер,
  вытесненный нотисом, не возвращает секции и не эмитит). Стиль
  `.mdn-notice` — в `resources/preview/index.html` (приглушённый `color-mix`,
  `white-space: pre-line`, центр).
- **Блокер 3 (stale-превью A→B→A)**. `g_lastEncodingNoticeBufferId`
  вынесен в anon-ns и сбрасывается: (1) `contentPipelineOnBufferActivated()`
  — новый экспорт `content_pipeline.h`, вызывается из `plugin.cpp`
  (`NPPN_BUFFERACTIVATED`) **до** `contentPipelinePushDocument(true)`;
  (2) `contentPipelineStop()`; (3) `contentPipelineStart()`; (4) в
  `pushTextToPreview` при `bufferChanged`; (5) после успешного UTF-8
  разбора (`splitSections`). Повторная активация того же ANSI-буфера снова
  шлёт нотис; `SCN_MODIFIED`-спам на активном ANSI-буфере — нет (гейт по
  `bufferId` остался).
- **Мелочи**: `readDocumentText` проверяет `SCI_GETCODEPAGE` ДО
  `SCI_GETLENGTH`/`SCI_GETTEXT` (ANSIC-текст зря не копируется);
  `src/utils/str.h` — убран `<windows.h>`, сигнатура
  `codePageToUtf8(std::string_view, unsigned int, std::string&)`,
  комментарий исправлен (CP_UTF8 — passthrough; pipeline НЕ конвертирует,
  а отказывает); `str.cpp` — `unsigned int` + `static_cast<UINT>`;
  `test_str.cpp` — `CP_UTF8` заменён на литерал `65001`.
- **Тесты**: `tests/cpp/test_show_notice.cpp` (`ShowNotice.*`, 9 тестов:
  экранирование кавычек/`\`/control, `\n` не как raw-байт, `→` декодируется
  из UTF-8, форма сообщения без `sections`/`setContent`, валидный JSON,
  kind экранируется, текст нотиса); `preview/test/show_notice.test.js`
  (`show_notice_js`, 7 тестов на DOM-шиме: схема, wire-JSON, очистка
  секций + один `.mdn-notice` без `sectionsChanged`, plain-text, отмена
  pending-рендера, вытеснение in-flight рендера, следующий `setContent`
  заменяет нотис); `test_str.cpp` `Str.CodePage*` по-прежнему зелёные.
- Подключено: `CMakeLists.txt` — `show_notice.cpp` в `MarkdownNative` и
  `mdn_core`, `tests/cpp/test_show_notice.cpp` в `mdn_tests`, ctest-тест
  `preview_show_notice_js`; `preview/package.json` — `test/show_notice.test.js`
  в `scripts.test`.
- Проверено (2026-12-28 11:21): `cmake --build --preset win-x64-debug` —
  **exit 0**, 0 warning/0 error, `MarkdownNative.dll` собран; мои TU под
  `/W4` чистые (`show_notice`, `content_pipeline`, `plugin`, `str`);
  `ctest --preset win-x64-debug` — **190/190** зелёные (включая
  `ShowNotice.*`/`Str.CodePage*` и `preview_show_notice_js`);
  `preview: npm test` — **73/73**; `npm run build` — бандл 171.0kb.
  (Пока шла верификация, `MarkdownNative.dll` временно не линковался
  из-за параллельных правок fix2 в `webview2_controller.cpp`; после их
  завершения (fix2 подтвердил) сборка зелёная — к Fix 5 отношения не
  имеет. ctest-номера сдвинулись 189→190 из-за теста, добавленного
  параллельной задачей; `preview_show_notice_js` — #190.)

### Fix 2: блокеры review-flash-2 закрыты (сделано, 2026-12-28 11:23)

Закрыты 5 блокеров вердикта REQUEST CHANGES по Fix 2 (обработка недоступности
WebView2) + мелочи; поколение (`g_lifecycleGeneration`) теперь захватывается
при РЕГИСТРАЦИИ каждого обработчика, а не читается из глобала в `Invoke`.

- `src/render/webview2_controller.h` — `setWebview2InitFailedCallback` заменён
  на `setWebview2FailedCallback(std::function<void(const std::string& reason,
  bool postBoot)>)`; новый экспорт `unsigned webview2LifecycleGeneration()`.
- `src/render/webview2_controller.cpp`:
  - `notifyWebviewFailed(reason, postBoot)` (try/catch, COM-граница) —
    единый канал «webview недоступен»; `g_webviewFailedCallback`;
  - **блокер 1**: синхронный `FAILED(CreateCoreWebView2Controller)` (:771-783)
    и ранний выход `parent == nullptr || g_environment == nullptr`
    (:756-764) теперь уведомляют панель (reason с hr / «skipped»);
  - **блокер 2**: `NavigationCompleted` с `isSuccess == FALSE` (:568-588):
    эскалируется только ЗАПИСАННАЯ навигация host-страницы
    (`navId == g_hostPageNavId`); отменённая/`about:blank` — лог; reason
    `WebView2 host page failed to load (webErrorStatus=…)`;
  - **блокер 3**: `issued` захвачен при регистрации в
    `ControllerCompletedHandler` (`const unsigned issued = g_lifecycleGeneration;`
    в `createControllerForPanel`, :769-770) и в `EnvironmentCompletedHandler`
    (`setIssuedGeneration`, :186/:814; поле `m_issuedGeneration` :227/:705);
    проверка `issued != g_lifecycleGeneration` в начале
    `WebMessageReceived` (:301), `NavigationCompleted` (:563),
    `ProcessFailed` (:636); `webview2PageReady(unsigned issued)` (:723) не
    зовёт callback для stale-поколения; wParam `kWebviewUnavailableMsg` =
    `issued`, lParam = postBoot; `g_webviewReadyGlobal = false` перенесён
    ДО `controller->Close()`/`Reset()` (:894);
  - **блокер 4**: политика `ProcessFailed` (:649-676): фатальны только
    `BROWSER_PROCESS_EXITED` (reason `WebView2 browser process exited`) и
    `RENDER_PROCESS_EXITED` (reason `WebView2 renderer process exited`; оба
    эскалируются и pre-, и post-boot; post-boot browser exit = «webview died» → та же
    панель); `GPU/UTILITY/SANDBOX_HELPER/PPAPI_*/FRAME_RENDER_PROCESS_EXITED
    /RENDER_PROCESS_UNRESPONSIVE/UNKNOWN` — только лог в любой фазе
    (комментарий: frame info в `ICoreWebView2ProcessFailedEventArgs` нет,
    поэтому `FRAME_RENDER` — subframe — остаётся логом);
  - мелочь: `destroyWebview2()` обнуляет `g_webviewFailedCallback` и
    `g_pageReadyCallback` (:906-907); `#else`-заглушки для новых экспортов
    (:931-932).
- `src/render/preview_panel.cpp`:
  - `kWebviewInitFailedMsg` → `kWebviewUnavailableMsg = WM_APP + 0x52`
    (wParam = generation, lParam = postBoot); `g_unavailableReason` /
    `g_unavailableGeneration`; колбэк `setWebview2FailedCallback` кладёт
    reason+generation и `PostMessageW(..., wParam=generation, lParam=postBoot)`;
  - обработчик (:310-344): проверка `generation == webview2LifecycleGeneration()
    && generation == g_unavailableGeneration` (stale игнор), pre-boot алярм
    игнор, если `g_pageReady` уже true; затем `destroyWebview2()`, сброс
    `g_webviewReady`/`g_pageReady`, **`contentPipelineOnWebviewFailed()`**,
    `g_initFailReason = g_unavailableReason`, `InvalidateRect`;
  - `previewPanelOnPageReady` (:558) восстанавливает `g_webviewReady = true`;
  - `paintFallback`: `DT_WORDBREAK | DT_EDITCONTROL` в обоих `DrawTextW`.
- `src/render/content_pipeline.h` — новый экспорт
  `contentPipelineOnWebviewFailed()` (:43).
- `src/render/content_pipeline.cpp` — **блокер 5**: `g_repushOnReady`;
  `contentPipelineOnWebviewFailed()` (:371-380) сбрасывает `g_pageReady=false`,
  ставит `g_repushOnReady=true` (не чистит `g_pendingJson`); в
  `contentPipelineOnPageReady()` (:364-368) при флаге — `pushTextToPreview(true)`
  (перепуш текущего документа после retry, иначе панель пустая до следующей
  правки); `contentPipelineStop()` сбрасывает и `g_repushOnReady` (:297).
- **Проверено** (после финальной правки reason-строк): все четыре пресета
  `win-x64-debug`, `win-x64-release`, `win-x86-debug`, `win-x86-release` —
  сборка exit 0, 0 warning/0 error, `MarkdownNative.dll` собран; `ctest` на
  каждом — **190/190**; `npm test` 73/73 (lead). Живая проверка
  сбоя WebView2 (битый `resources/preview/index.html`, kill browser-процесса)
  не проводилась — только сборка/тесты. Не закоммичено.

### Аудит-фикс XSS-санитайзера (сделано, 2026-12-27)

- `preview/src/core/html_sanitizer.js`: рекурсивная санитизация
  (`sanitizeNode`) на основе DOM-парсера вместо regex-декодирования;
  unwrap неизвестных тегов с сохранением текста; allowlist атрибутов;
  URL-политика (P1.10) сохранена.
- `preview/test/sanitizer_dom.test.js` — 6 DOM-тестов разворачивания
  вложенных полезных нагрузок (`<img onerror>` внутри unwrap, `<style>`
  cdruckenbold, entity-обходы).
- `resources/preview/index.html`: CSP ужесточён — `script-src 'self'`
  (инлайн убран), бутстрап вынесен в `resources/preview/boot.js`.
- `CMakeLists.txt`: тест `preview_sanitizer_dom_js`.
- Проверено: `npm test` 39/39, ctest x64-debug зелёный, бандл 166.6kb.

### Аудит-фикс WebView2 lifecycle race (сделано, 2026-12-27)

- `src/render/webview2_controller.cpp`: generation-счётчики
  `g_lifecycleGeneration` / `g_environmentIssuedGeneration` /
  `g_controllerIssuedGeneration`; stale-комплеты Environment/Controller
  игнорируются (осиротевший controller закрывается `Close()`);
  `NavigationCompleted` проверяет `get_IsSuccess()` (провал навигации больше
  не выставляет `webview2PageReady`); `destroyWebview2()` первым делом
  инкрементирует поколение. Всё в UI-потоке N++.

### M4 taskToggle — клик чекбокса правит исходник (сделано, 2026-12-28)

Подход: markdown-it токены не несут байтовых оффсетов источника, поэтому
чекбокс несёт порядковый номер в секции (`data-mdn-task-index`) и состояние
источника на момент рендера (`data-mdn-task-marked`); клик ре-сканирует
текст секции для N-го маркера и вычисляет UTF-8 байтовый оффсет
(UTF-16→UTF-8 конвертация), C++ валидирует байт маркера перед правкой.

**LIVE-проверено 2026-12-28** (Debug-сборка в Program Files, файл
`.npp-portable/md-content.md`): клик по первому чекбоксу →
`taskToggle{offset:177,checked:true}` → `taskToggle: marker at byte 177 ->
[x]` → SCN_MODIFIED → повторный setContent → sectionsChanged
(renderMs=1 rttMs=26). Флип в буфере подтверждён логом applyTaskToggle.
Примечание: проверка на .txt-файле корректно блокируется («not a markdown
buffer») — гейт работает.

- `preview/src/core/tasklist.js`: core-рула пишет `state.env.mdnTaskOrdinal`
  счётчик (**исправлено с `env` → `state.env`: несуществующая переменная
  валила весь рендер task-документов — см. «ГОРЯЧЕЕ»**); renderer
  `paragraph_open` эмитит
  `<input type=checkbox ... data-mdn-task-index=N data-mdn-task-marked=0|1>`.
- `preview/src/core/html_sanitizer.js`: `data-mdn-task-index`,
  `data-mdn-task-marked` в ALLOWED_ATTRS.
- `preview/src/core/utf8_offsets.js`: `sliceSectionsByUtf8Offsets`
  возвращает `startOffset` (байтовый) в каждом объекте секции.
- `preview/src/core/section_pipeline.js`: `renderSection(text, preset,
  sectionStart, slugRegistry)` — env `mdnSectionStart` + общий на документ
  реестр слагов (см. ниже фикс дубликатов якорей).
- `preview/src/main.js`: `state.lastContent` ({text, sections} последнего
  рендера); `TASK_MARKER_RE` + `nthTaskMarkerByteOffset(sectionText,
  ordinal)` — UTF-16→UTF-8 скан; `routeTaskClick(event)` — click-listener на
  контейнере: INPUT[checkbox] → ближайшая `.mdn-section` → секция по id →
  оффсет → `coreMessages.taskToggle(absolute, nextChecked)`;
  `state.lastContent` обновляется в `runRender`.
- `src/render/task_toggle.{h,cpp}` — парсер
  `parseTaskToggleMessage(json, outOffset, outChecked)` (тот же формат
  строгости, что link_click: `\uXXXX`+суррогаты, unknown keys skip,
  trailing garbage reject; uint64 c overflow-guard `value > (MAX-digit)/10`).
- `src/render/task_toggle_command.{h,cpp}` — `applyTaskToggle(offset,
  checked)`: гейты markdown-буфер/readonly/длина; валидация байта по
  `offset+1` (' '/'x'/'X') через `SCI_GETCHARAT` (stale-оффсет не может
  испортить документ); `SCI_SETTARGETRANGE(offset+1, offset+2)` +
  `SCI_REPLACETARGET` 1 байт внутри `SCI_BEGINUNDOACTION`/`ENDUNDOACTION`.
- `src/render/preview_panel.cpp`: ветка `"type":"taskToggle"` в
  `onPreviewMessage` → parse → apply.
- `CMakeLists.txt`: `task_toggle.cpp` в `mdn_core`, `task_toggle_command.cpp`
  в `MarkdownNative`, `tests/cpp/test_task_toggle.cpp` в `mdn_tests`,
  `preview_task_toggle_js` в ctest.
- `tests/cpp/test_task_toggle.cpp` — 5 кейсов (валидные кадры, whitespace,
  UINT64_MAX, малформы, overflow, типы).
- `preview/test/task_toggle.test.js` — 7 кейсов (ordinal-скан, ordered
  списки, кириллица до буллета, emoji-суррогат, indented, `[x]` в абзаце не
  маркер, unknown ordinal → null). `preview/package.json` test script.
- Проверено: ctest win-x64-debug — **169/169 passed**; `npm test` 46/46;
  бандл 168.1kb. **Live-проверено (см. выше)**: рендер + клик чекбокса
  end-to-end в реальном N++ 8.9.9.1 x64 (Program Files, Debug-сборка).
  Не проверялось живьём: x86-сборка, клик на документе >2 секций.

### Фикс дубликатов anchor id (сделано, 2026-12-28)

- `preview/src/core/section_pipeline.js` + `anchors.js`: раньше
  `env.mdnUniqueSlug` создавался заново на КАЖДЫЙ `md.render` секции, два
  одинаковых заголовка в разных секциях получали одинаковые `id` →
  якорная навигация ломалась. Теперь `applySectionUpdates` создаёт ОДИН
  `createSlugRegistry()` на документ и передаёт его через env во все
  `renderSection`-вызовы (неизменённые секции свой id сохраняют из
  previousState — консистентно, т.к. slug зависит только от порядка
  заголовков ДО него, а порядок стабилен между рендерами).
- Покрыто косвенно `preview/test/sections.test.js` (6/6).


### P1.9 — Paste as Markdown (сделано в рабочем дереве)

- `src/edit/html_to_markdown.{h,cpp}` — чистый потоковый конвертер CF_HTML/HTML →
  Markdown (`mn::edit::htmlToMarkdown`, `parseCfHtmlHeader`, `extractCfHtmlFragment`,
  `detectCharsetFromHtml`, `withLineEndings`); добавлен в `mdn_core`.
- `src/edit/paste_command.{h,cpp}` — Win32-часть: чтение `HTML Format`/`CF_UNICODETEXT`,
  перекодировка по charset из заголовка/`<meta>`, вставка через
  `SCI_TARGET*`+`SCI_REPLACETARGET` в `SCI_BEGINUNDOACTION`/`SCI_ENDUNDOACTION`,
  fallback на простой текст; гейт `npp::isMarkdownBuffer()`.
- `src/main/plugin.cpp` (+`plugin.h`): новый пункт меню [4] «Paste as Markdown»
  (`kPasteAsMarkdownIndex = 4`, `kFuncCount = 8`; Auto-show Preview сдвинут на [5],
  сепаратор [6], About [7]).
- `tests/cpp/test_html_to_markdown.cpp` — 34 GoogleTest-кейса (CF_HTML-оффсеты,
  заголовки, абзацы, inline-стили, pre, ссылки/картинки, списки, цитаты, таблицы,
  entities, пропуск style/script, переносы строк).
- `docs/CHANGELOG.md` — запись в `## Unreleased`.
- Проверено: `cmake --build --preset win-x64-debug` без предупреждений `/W4`;
  `ctest --preset win-x64-debug` — 100/100 passed (включая 34 новых кейса).
- Не проверялось живьём: вставка из Chrome/Firefox/Word в реальном N++ (нужен запуск
  N++ и ручной чек-лист), а также x86-сборка.

### P1.6 — аудит scroll-sync (сделано в рабочем дереве)

- Аудит по §5.4: двунаправленность и «последний скроллит» — есть (C++ 16 ms pump →
  `editorScrolled`; JS scroll → `previewScrolled`; settle 100 мс с обеих сторон);
  анимации нет — `window.scrollTo` мгновенный (`kScrollAnimMs`, `kAnchorScrollMs`
  задокументированы как неиспользуемые); ветки «500 мс при skipAnimation» нет;
  догрузка изображений не триггерит re-measure; resize пересчитывается live на JS.
- `preview/src/core/scroll_math.js` — чистые `clamp`, `posInSection`,
  `sectionCoordsFromAnchor`, `targetScrollTop`; `main.js` меряет DOM и вызывает их;
  `preview/test/scroll_sync.test.js` — 12 тестов (`preview_scroll_sync_js` в ctest).
- `src/render/scroll_sync.{h,cpp}`: `scrollSyncOnBufferPushed(bufferId)` при смене
  буфера (`content_pipeline.cpp`, `bufferChanged`); `g_layout.stale` блокирует обе
  ветки до валидного `sectionsChanged`; `scrollSyncOnSectionsChanged(count)` сверяет
  `currentBufferId()` с запомненным и число секций с `splitSections(documentText())`;
  после восстановления — settle-окно 100 мс для preview→editor.
- `SectionGeometry`/`heights` удалены: `preview_panel.cpp` считает только число
  секций (`{"id"`), высоты читаются live в JS.
- Проверено: `cmake --build --preset win-x64-debug` (без /W4 предупреждений),
  `ctest --preset win-x64-debug` — 124/124 passed (с учётом параллельно
  добавленных тестов table_format), `preview` `npm test` — 25/25,
  `npm run build` (бандл 164.4kb). Не проверялось живьём: переключение вкладок и
  прокрутка в реальном N++.

### P1.8 — Format Table (сделано в рабочем дереве)

- `src/edit/table_format.{h,cpp}` — чистая логика GFM-таблиц (`mn::edit`):
  `parseTableBlock(lines) -> std::optional<GfmTable>`, `formatTable(const GfmTable&) ->
  std::vector<std::string>`, `utf8Width(string_view) -> int` (кодпоинты UTF-8, не байты),
  `lineHasUnescapedPipe(line)`, `findTableBlockAtCursor(text, cursorOffset)` и
  `formatTableAtCursor(text, cursorOffset) -> std::optional<TableFormatEdit>`
  (замена + маппинг курсора в ту же строку/ячейку). Определение блока: максимальный
  прогон подряд идущих строк с неэкранированным `|`, вторая строка — разделитель
  (`| : - пробелы`, ≥1 дефис, ячейки `^:?-+:?$`), заголовок не длиннее разделителя;
  ширина колонки = max по кодпоинтам, минимум 3 (`kMinColumnWidth`);
  `\|` сохраняется в ячейке как есть; крайние пайпы — по стилю заголовка; выравнивания
  `:---` / `:---:` / `---:` сохраняются; пустые/недостающие ячейки добиваются.
- `src/edit/table_command.{h,cpp}` — Win32/Scintilla-адаптер `cmdFormatTable()`:
  гейт `npp::isMarkdownBuffer()`, чтение документа через `SCI_GETTEXTRANGEFULL`
  (`Sci_TextRangeFull`), курсор/начало выделения (`SCI_GETSELECTIONSTART`), замена
  блока через `SCI_SETTARGETRANGE` + `SCI_REPLACETARGET` внутри
  `SCI_BEGINUNDOACTION`/`SCI_ENDUNDOACTION` (один undo-шаг), возврат каретки в ту же
  ячейку; повторный вызов на уже отформатированной таблице — no-op без undo-шага.
- `src/main/plugin.cpp` (+`plugin.h`): пункт меню «Format Table» (`kFormatTableIndex = 6`,
  `kFuncCount = 9`), вставлен после «Auto-show Preview» [5] перед сепаратором [7];
  About сдвинут на [8]; индексы 0..5 не перенумеровывались. Параллельно другие агенты
  добавили Export HTML/Print ([7], [8]) — lead выровняет порядок при слиянии.
- `tests/cpp/test_table_format.cpp` — 24 GoogleTest-кейса (2×2, выравнивания, разные
  ширины, кириллица/эмодзи, пустые ячейки, `\|`, `\\|`, `|` внутри `` `code` ``,
  CRLF/LF, один столбец, строки без крайних пайпов, no-op без разделителя/вне таблицы,
  идемпотентность, маппинг курсора, границы блока).
- `CMakeLists.txt`: `src/edit/table_format.cpp` в `mdn_core` и `MarkdownNative`,
  `src/edit/table_command.cpp` в `MarkdownNative`, `tests/cpp/test_table_format.cpp`
  в `mdn_tests`. `docs/CHANGELOG.md`: строка в `## Unreleased`.
- Проверено: `cmake --preset win-x64-debug`, `cmake --build --preset win-x64-debug`
  (без предупреждений `/W4`), `ctest --preset win-x64-debug` — **125/125 passed**
  (включая 24 новых TableFormat-теста). Не проверялось живьём: запуск команды в
  реальном N++ и x86-сборка.

### P1.4 — Export HTML + Print (сделано в рабочем дереве)

- `src/render/export_html.{h,cpp}` — чистые функции: `defaultExportName(bufferPath)`
  (замена последнего расширения на `.html`, пустой путь → `Untitled.html`),
  `buildRequestExportJson()`, `parseExportHtmlMessage(json, outHtml)` (полный
  JSON-парсер `exportHtml{v:1,html}`, `\uXXXX` + суррогаты, лишние ключи
  пропускаются), `writeExportFile(path, html)` (ofstream binary, UTF-8 без BOM).
- `preview/src/main.js` + `preview/src/core/export_document.js`: обработчик
  `requestExport` → `exportCurrentDocument()` (flush 25 мс дебаунса, ожидание
  очереди рендера, клон `#mdn-preview-content`, чекбоксы → `disabled`, CSS из
  `<style>` документа) → `buildExportDocument()` → `exportHtml` в C++.
- `src/render/preview_panel.cpp`: в `onPreviewMessage` ветка `exportHtml` →
  `parseExportHtmlMessage` → `writeExportFile(g_pendingExportPath)`; публичные
  `requestHtmlExport(savePath)` / `printPreview()` (отложенный экспорт до
  `previewPanelOnPageReady`, отложенная печать до следующего `sectionsChanged`
  через `WM_APP+0x51` на панель).
- `src/render/webview2_controller.cpp`: `showPrintUI()` —
  `ComPtr<ICoreWebView2_16>::ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_SYSTEM)`
  (нативный диалог Windows); добавлены `#else`-заглушки для сборки без SDK.
- `src/main/plugin.cpp` (+`plugin.h`): пункты «Export HTML...» [7] и «Print...» [8]
  (`kExportHtmlIndex = 7`, `kPrintIndex = 8`, `kFuncCount = 11`, сепаратор [9],
  About [10]); `cmdExportHtml()` — `createPanel()` + `contentPipelineRenderOnDemand()`
  + `GetSaveFileNameW` (фильтр HTML/All, `lpstrDefExt = html`, `OFN_OVERWRITEPROMPT`);
  `cmdPrint()` — `createPanel()` + `contentPipelineRenderOnDemand()` +
  `printPreview()`. Индексы 0..6 не перенумеровывались (Format Table добавлен
  параллельно); порядок меню: Toggle Preview, sep, Enable, Synchronize Scrolling,
  Paste as Markdown, Auto-show Preview, Format Table, Export HTML..., Print..., sep,
  About — lead может переставить при слиянии.
- `resources/preview/index.html`: блок `@media print` (светлые токены, скрытый
  статус-бар, перенос кода, без max-width).
- `tests/cpp/test_export_html.cpp` — 9 тестов (имя файла, JSON-запрос/ответ,
  экранирование, суррогаты, запись без BOM); `preview/test/export_document.test.js`
  — 6 тестов (`preview_export_js`); `preview/package.json`: test script.
- `CMakeLists.txt`: `export_html.cpp` в `mdn_core` и `MarkdownNative`,
  `test_export_html.cpp` в `mdn_tests`.
- Проверено: `cmake --build --preset win-x64-debug` (без /W4 предупреждений),
  `ctest --preset win-x64-debug` — **125/125 passed**, `preview` `npm test` — 25/25,
  `npm run build` (164.4kb). Не проверялось живьём: реальный диалог печати,
  сохранение файла через диалог в N++, отображение экспорта в браузере, x86-сборка.

### P1.10 — Безопасность ссылок и HTML (сделано в рабочем дереве)

- Аудит (до правок): `linkClick` из JS в C++ не обрабатывался вовсе (ни в
  `webview2_controller.cpp`, ни в `preview_panel.cpp`; `main.js` не перехватывал
  клики; `coreMessages.linkClick` в `api.js` был объявлен, но не использовался;
  `ShellExecuteW` в `src/` отсутствовал). `NavigationStarting` /
  `FrameNavigationStarting` / `WebResourceRequested` не были подключены:
  клик по http-ссылке или `window.location` уводил WebView с host-страницы
  (страница `preview/index.html` подменялась внешним сайтом), `target=_blank` /
  `window.open` отменялись (`put_Handled(TRUE)`), но без проверки URI;
  `LaunchingExternalUriScheme` не отменялся; настройки WebView2 были
  дефолтными (DevTools/контекстное меню/скрипт-диалоги включены). Санитайзер
  (`preview/src/core/html_sanitizer.js`) блокировал только
  `javascript:`/`vbscript:`/`data:` (denylist) — `file:`, `shell:`, `ms-*:`,
  `ftp:`, `mailto:` и protocol-relative проходили в `href`; `src` разрешал
  `https://`-картинки (автозагрузка без клика); `iframe`/`script`/`object`
  в ALLOWED_TAGS отсутствуют (разворачиваются, т.е. не исполняются).
- `src/utils/url_safety.{h,cpp}` — чистая политика (`mdn_core`):
  `isSafeExternalUrl` (строго `http://`/`https://`, схема case-insensitive,
  непустой authority; отклоняет управляющие символы/пробелы внутри, `\`,
  `"`, `<`, `>`, `https:/slash`, `//host`, UNC, `https://` без хоста и т.п.),
  `isInternalPreviewUri` (точное совпадение с host-страницей после нормализации:
  регистр, `\`→`/`, отбрасывание `?`/`#`, percent-decode),
  `isInternalPreviewResource` (только файлы внутри `preview/`; `..`/`.`/пустые
  сегменты запрещены).
- `src/render/external_launch.{h,cpp}` — единственный выход в ОС:
  `openExternalUrl(url, context)` → `isSafeExternalUrl` → `ShellExecuteW("open")`;
  всё остальное — `Log::warn` и `false`.
- `src/render/link_click.{h,cpp}` — `parseLinkClickMessage` (полный JSON-парсер
  сообщения `{"type":"linkClick","v":1,"url":"..."}`, `\uXXXX` + суррогаты;
  проверяет только форму — политику URL применяет вызывающий).
- `src/render/preview_panel.cpp` — `onPreviewMessage`: ветка `linkClick` →
  `parseLinkClickMessage` → `openExternalUrl(..., "linkClick")`; битое
  сообщение — `Log::warn`, игнор.
- `src/render/webview2_controller.cpp` (P1.10): `toFileUri` + `g_internalPageUri` /
  `g_internalDirUri`; `get_Settings` → `AreDevToolsEnabled(FALSE)`,
  `AreDefaultContextMenusEnabled(FALSE)`, `AreDefaultScriptDialogsEnabled(FALSE)`,
  `AreHostObjectsAllowed(FALSE)`; `NavigationStarting` — пропускает только
  host-страницу, остальное `put_Cancel(TRUE)`, и только при
  `IsUserInitiated && isSafeExternalUrl` открывает в системном браузере;
  `FrameNavigationStarting` — только ресурсы `preview/`; `NewWindowRequested` —
  всегда `put_Handled(TRUE)`, http(s) по клику пользователя → системный браузер;
  `WebResourceRequested` (`AddWebResourceRequestedFilter(L"*", ALL)`) — только
  внутренние файлы, остальное синтетический 403; `LaunchingExternalUriScheme`
  (через `ICoreWebView2_18`, если рантайм поддерживает) — всегда `put_Cancel(TRUE)`;
  `PermissionRequested` — `COREWEBVIEW2_PERMISSION_STATE_DENY`.
- `resources/preview/index.html` — CSP meta (`default-src 'none'`;
  `script-src 'self' 'unsafe-inline' file:`; `img-src file: data:`; `connect-src
  'none'`; `frame-src`/`child-src`/`object-src`/`media-src`/`base-uri`/`form-action`
  `'none'`) — вторая линия защиты; проверено headless-Edge на `file://`
  (inline + внешний скрипт исполняются, локальная картинка грузится, внешняя
  блокируется).
- `preview/src/core/link_policy.js` — чистая `classifyLinkHref`: `'anchor'`
  (`#id`, локальный анимированный скролл 360 мс), `'external'` (строго
  `http(s)://` с непустым authority → `linkClick` в C++), `'blocked'` (всё
  остальное). `preview/src/main.js`: обработчики `click`/`auxclick` (средняя
  кнопка) на контейнере, `preventDefault()` всегда; `scrollToAnchor` с ease-out
  cubic за `kAnchorScrollMs`; `kAnchorScrollMs` теперь используется
  (`constants.js` обновлён).
- `preview/src/core/html_sanitizer.js`: `safeUrl(value, kind)` — allowlist
  вместо denylist: `href` — только `#fragment` или `http(s)://host…`; `src` —
  только относительный путь внутри `preview/` (без схемы, `//`, `/`, `\`,
  `..`); `data:`/`javascript:`/`file:`/`shell:`/`ms-*`/… отбрасываются;
  `safeUrl` экспортирована для тестов.
- `preview/test/url_safety.test.js` — 8 тестов (link_policy + safeUrl);
  `package.json` test script и `CMakeLists.txt` (`preview_url_safety_js`).
- `tests/cpp/test_link_safety.cpp` — 17 GoogleTest-кейсов: `isSafeExternalUrl`
  (http/https, регистр, пробелы, опасные схемы, относительные/битые формы,
  управляющие символы, похожие на схему строки), `isInternalPreviewUri`,
  `isInternalPreviewResource`, `parseLinkClickMessage`.
- `CMakeLists.txt`: `external_launch.cpp`, `link_click.cpp`, `url_safety.cpp` в
  `MarkdownNative`; `url_safety.cpp`, `link_click.cpp` в `mdn_core`;
  `target_link_libraries(MarkdownNative PRIVATE shell32)`.
- Проверено: `cmake --preset win-x64-debug`; `cmake --build --preset win-x64-debug`
  — без предупреждений `/W4` (MarkdownNative, mdn_core, mdn_tests); `ctest --preset
  win-x64-debug` — **143/143 passed** (включая 17 LinkSafety + `preview_url_safety_js`);
  `node preview/test/*.test.js` — 33/33; бандл пересобран (`node esbuild.config.mjs`,
  `mdn-preview.js` 166.5 kb). Не проверялось живьём (N++ не запускался): реальный
  клик по ссылке/якорю в WebView2, отмена навигации в рантайме, поведение
  `WebResourceRequested` при загрузке host-страницы, диалог печати. Остаточные
  риски: локальные относительные картинки вне `preview/` больше не загружаются
  (по замыслу); удалённые http(s)-картинки не отображаются (по замыслу §10);
  `LaunchingExternalUriScheme` — только при рантайме с `ICoreWebView2_18`;
  x86-сборка не проверялась.

## Аудит-фиксы 0.7.0: итоговое состояние (2026-12-28 12:10)

Все восемь фиксов двух аудитов реализованы; Fix 1–3 и 5 одобрены
ревьюерами, Fix 4 перевыполнен по вердикту review-flash-3 (см. ниже),
Fix 6/7/8 описаны в CHANGELOG. Полный прогон: x64-debug / x64-release /
x86-debug / x86-release — ctest **190/190**, `/W4` без предупреждений;
`npm test` 91/91; бандл пересобран. Версия всех DLL 0.6.11.0 (rc-макросы
и About согласованы; CHANGELOG ведёт раздел Unreleased поверх 0.6.11 —
релиз будет 0.7.0).

- **Fix 4 v3 (reserved-set, перевнёс после REQUEST CHANGES)**:
  `preview/src/core/anchors.js` — `createSlugRegistry(seedIds)` (единственная
  фабрика): реестр — множество занятых id, кандидат `base`, `base-1`,
  `base-2`… до первого свободного, выбранный сразу резервируется.
  Починен и предсуществующий дефект полного рендера: `# Dup/# Dup/# Dup 1`
  теперь `dup, dup-1, dup-1-1` (было `dup, dup-1, dup-1` — дубль).
  `preview/src/core/section_pipeline.js`: в entry секции хранится
  `emittedIds` (фактические id, собранные обёрткой реестра в
  `renderSection`); сид нового реестра — `emittedIds` всех unchanged-секций;
  `mergeRegistries`, `slugSeenBefore/After`, `exportSeen`/`seed` удалены.
  Инвариант: уникальность id в любом сценарии правки (first/middle/last,
  delete, rename, insert) + стабильность свободных id (`# A/# B` с правкой
  body первой больше не даёт `a-1`). Тесты: `incremental_slug.test.js`
  13 (8 прежних + 5 новых: Chapter/Chapter-1, Version/Version-1,
  Dup2/Dup/Dup, стабильность A/B, full-render Dup/Dup/Dup-1).
- **Fix 5 (не-UTF-8 буферы)**: `SCI_GETCODEPAGE`-гейт до чтения текста;
  не-UTF-8 буфер → notice-канал `showNotice` (`src/render/show_notice.{h,cpp}`,
  `div.mdn-notice` в main.js, отмена pending/in-flight рендеров, без
  sectionsChanged/статистики), один раз на активацию буфера; конвертация —
  только в `Paste as Markdown` (`codePageToUtf8`). Закрыт ревью Ergo
  (APPROVE) и fix5-notice-blockers; детали в `docs/HANDOFF.md:453–517`.
- **Fix 2 (сбой WebView2)**: единый `notifyWebviewFailed`, повторы по
  поколениям контроллера, `contentPipelineOnWebviewFailed` + re-push,
  `ProcessFailed` fatal только для BROWSER/RENDER_PROCESS_EXITED; закрыт
  fix2-webview-blockers (4 пресета 190/190; живой сбой рантайма не
  воспроизводился — отмечено как непроверенное).
- **Fix 6 (таблицы)**: `preview/src/core/tables.js` — `div.table-wrapper`
  + `align` из `text-align` маркеров; санитайзер и экспорт сохраняют оба;
  golden `table_align.md` + 8 юнит-тестов.

## Финальное ревью Fix 5 (review-flash-6) и его закрытие (2026-12-28 15:45)

Вердикт review-flash-6 (DeepSeek-v4.1-Flash, слепое ревью Fix 5):
**REQUEST CHANGES** — 1 блокер, 1 major, 2 minor/note. Все пункты закрыты.

- **[BLOCKER] Битый UTF-8 в UTF-8-буфере**: гейт проверял только
  `SCI_GETCODEPAGE==65001`, но не валидность байтов. `utf8ToWide` при
  невалидной последовательности деградирует в U+FFFD (3 байта UTF-8), JS
  считает оффсеты по декодированному тексту → дрейф 2 байта на битый байт →
  клик по первому чекбоксу правит ВТОРОЙ (воспроизведено пробой ревьюера:
  `# H\n\n\xFF\xFF\n- [ ] [ ] x\n`, raw offset 10 → JS reports 14).
  Пути достижения: paste last-resort `return std::string(bytes)`
  (paste_command.cpp), система с CP_ACP=65001, сторонние вставки.
  **Фикс**: `utils::isValidUtf8` (строгий MB_ERR_INVALID_CHARS, вынесен из
  paste_command в общий utils/str); `pushTextToPreview` при невалидном
  тексте → encoding notice (тот же канал, отдельный лог «not valid UTF-8
  (raw invalid bytes)»). Тест: `Str.IsValidUtf8Gate` (8 кейсов, включая
  байтовую пробу ревьюера). Живая проверка эвристики N++: файл с битыми
  байтами открывается как cp=0 (ANSI) даже с BOM — штатный путь открытия
  ловится старым cp-гейтом; новый гейт закрывает оставшиеся пути.
- **[MAJOR] Print/Export на notice-документе**: `cmdPrint` ставил
  `g_printPending=true`, notice не шлёт `sectionsChanged` → флаг срабатывал
  на следующем рендере ЧУЖОГО буфера (диалог печати не того документа) или
  никогда; `cmdExportHtml` писал текст notice как «документ».
  **Фикс**: `contentPipelineContentAvailable()` (чистая проверка гейтов
  активного буфера) — обе команды отказывают с MessageBox «not valid UTF-8,
  Convert...»; JS `exportCurrentDocument` дополнительно refuses при
  `state.noticeEl` (гонка с pending push).
- **[MINOR] Дубль notice после webview recovery**:
  `contentPipelineOnPageReady` флашит `g_pendingJson` (notice), потом
  re-push пересобирает notice из живого буфера → двойная отправка.
  **Фикс**: `g_pendingJson.clear()` в ветке `g_repushOnReady`.
- **[NOTE] Не фиксировалось (осознанно)**: BOM — N++ срезает при загрузке
  (Utf8_16_Read), штатный путь безопасен; ручной ввод U+FEFF mid-file в
  markdown-it 8.4.1 не срезается (заголовок не распознаётся) — NOTE на
  устойчивость; taskToggle без bufferId (зависший клик из другого буфера
  может флипнуть маркер по совпавшему оффсету) — пре-существующее, в
  backlog; `window.mdnPreviewStatus` из boot.js нигде не вызывается
  (статус-бар `#mdn-status` не обновляется) — пре-существующее, backlog.

**Верификация**: x64-debug / x64-release / x86-debug / x86-release —
ctest **191/191** (+1 `Str.IsValidUtf8Gate`), `/W4` чисто; `npm test` 91/91;
бандл пересобран (маркер guard в mdn-preview.js:26).

**Деплой (§14)**: Program Files — DLL 594432 байт (15:24:25) + бандл
EBD93D5A… (хеш совпал с рабочим); .npp-portable — то же. Попутно найден и
починен баг `scripts/dev_install.ps1`: `Copy-Item` каталога в СУЩЕСТВУЮЩИЙ
`preview` клал бандл в `preview\preview\...` и оставлял stale-файлы — теперь
копируется содержимое; артефакт `preview\preview` в Program Files удалён.
Живой smoke основной установки: «Main install smoke» → рендер 8 мс, TOC OK;
портативка: ANSI-файл → cp-гейт → notice (по логу), валидный UTF-8 →
рендер 32 мс. UAC-диалоги дважды отменялись, третий/четвёртый подтверждены.

**Итоговое дерево**: `preview/src/main.js`, `scripts/dev_install.ps1`,
`src/edit/paste_command.cpp`, `src/main/plugin.cpp`,
`src/render/content_pipeline.{h,cpp}`, `src/utils/str.{h,cpp}`,
`tests/cpp/test_str.cpp` — модифицированы; CHANGELOG Unreleased +3 записи.
Коммит после этого обновления HANDOFF.

Ревью-статус на 12:10: Fix 3 — APPROVE (flash-3, фаззинг 200K split /
20K документов); Fix 5 — APPROVE (ergo-5 финальный); Fix 4 v3 — отправлен
на повторное ревью flash-3 (m11668); Fix 2 — отправлен flash-2 (m11625,
ответа ещё нет); Fix 6 — отправлен flash-5/ergo-5 (m11292).

Обновление 12:25 — все ревью закрыты APPROVE:

- **Fix 4 v3** — APPROVE flash-3 (fuzz 1500 документов / 4310
  инкрементальных шагов, 0 дублей). По замечаниям 1 и 3 починен шим
  `ShimElement` в `incremental_slug.test.js` (move-семантика
  appendChild/insertBefore) и обновлены устаревшие комментарии про
  absolute-seed; npm test 91/91.
- **Fix 2** — APPROVE flash-2. Рекомендация 3.1 закрыта сразу:
  `contentPipelineOnWebviewFailed()` теперь сбрасывает
  `g_lastEncodingNoticeBufferId` и `g_largeNoticeSent` (восстановленная
  после смерти webview панель пере-показывает notice для ANSI/>2 МБ
  буферов вместо пустого экрана); все 4 пресета пересобраны, 190/190.
  Остаточные рекомендации flash-2 (не блокеры, backlog): generation-guard
  для NavigationStarting/FrameNavigationStarting/NewWindowRequested/
  WebResourceReceived, reason при синхронном отказе env, политика
  RENDER_PROCESS_UNRESPONSIVE/UNKNOWN (сейчас log-only осознанно),
  ICoreWebView2ProcessFailedEventArgs2 для cause/exit code, тесты
  isFatalProcessFailedKind/buildFallbackText/content_pipeline-состояний.
- **Fix 6** — APPROVE flash-5 (O(n²) rewriteAlignAttrs закрыт:
  108.8 КБ за 10.5 мс против 1656 мс раньше; golden gfm/table_align.md).

Деплой и живая проверка (12:28–12:33):

- Коммит `309a817` (весь Fix 1–8, 47 файлов) запушен в origin/main.
- **Program Files** (основная установка, §14 приоритет): DLL 0.6.11.0
  Release x64 + WebView2Loader + бандл; хеши DLL/бандла сверены с
  сборкой. Первый деплой при запущенном N++ не прошёл (файл залочен) —
  N++ закрыт, повторный деплой через elevation OK.
- **.npp-portable**: та же DLL + бандл, хеши сверены.
- **Live-smoke** (основной N++, запущен `Invoke-CimMethod` с
  `-nosession`, файл с `# Dup/# Dup/# Dup 1` + task-list + GFM-таблица):
  3 секции отрендерены, TOC со слагами ушёл, budget renderMs=8 rttMs=8;
  фон превью #f3f3f3, текст в превью рисуется; renderError в логе
  после деплоя отсутствует (последний «env is not defined» — 01:09,
  до фикса tasklist). Слаги проверены напрямую:
  `createSlugRegistry()` на `['Dup','Dup','Dup 1']` →
  `["dup","dup-1","dup-1-1"]`; golden smoke-прогон подтвердил чекбоксы
  (input type=checkbox с data-mdn-task-*), table-wrapper + align
  left/center/right в DOM. Пиксельная проверка рамок чекбоксов не
  дала однозначного сигнала (пороги цвета) — DOM/golden-уровень
  покрывает; живой скролл-синк и клик чекбокса вручную не проверялись
  (требуют интерактива), покрыты тестами.
- Временные smoke-файлы (smoke_fixes.md, golden smoke_live.*) удалены.

Не сделано (backlog, не блокеры — подтверждено ревью): move-семантика
DOM-шима (сценариев перестановок в тестах нет), длинная строка
`tasklist.js:65` (prettier), `mdnSectionStart` в env не используется
такими правилами, фаззинг-хелпер якорей, юнит-тест
`cfHtmlToUtf8`/`decodeFragmentBytes` (paste-путь).

## Дальнейшие действия

## В работе: плавный скроллинг превью (2026-12-28 17:41)

Требование владельца (m12198): плавный скролл превью через флаг браузера с
отключением в меню плагина; готовый код — на слепое кросс-ревью двум моделям,
несколько итераций, затем подробный отчёт.

Реализовано в рабочем дереве (не закоммичено, поверх незакоммиченных
Fix 1–8 / audit-остатков — коммит по-прежнему отложен владельцем):

- `Settings.smoothScrollingEnabled` (INI `[Settings] SmoothScrolling`,
  default ON) — settings_store.{h,cpp}.
- WebView2 environment options: `CoreWebView2EnvironmentOptions` (ComPtr —
  создание асинхронное) с `--enable-smooth-scrolling` /
  `--disable-smooth-scrolling` по настройке; оба флага явные, чтобы меню
  всегда побеждало OS-настройку анимации; держится в
  `g_environmentOptions`, Reset в destroyWebview2 — webview2_controller.cpp.
- `restartPreviewWebview()` (preview_panel.cpp): destroyWebview2 +
  сброс флагов (webviewReady/pageReady/initFailReason/pendingExport/
  printPending) + contentPipelineOnWebviewFailed() + tryInitWebview2();
  панель и докинг не трогаются, документ перепушится после boot.
- Меню: пункт 10 «Smooth Scrolling» (check), `cmdToggleSmoothScrolling`,
  kFuncCount 12→13, About сдвинут на индекс 12 — plugin.{h,cpp}.
- Тест: `TEST(SmoothScrolling, SettingDefaultsToOn)` — test_auto_show.cpp.
- CHANGELOG: запись Added (smooth wheel scrolling via Chromium switch).

Проверено: сборка всех 4 пресетов без warnings, ctest 192/192 на всех
четырёх. Дальше: слепое кросс-ревью (review-ergo + review-flash, итерации
до APPROVE), после вердиктов — деплой Program Files + .npp-portable,
живой smoke (вкл/выкл тумблера), отчёт владельцу.

1. ~~Аудит-фиксы XSS / WebView2 race / taskToggle / дубликаты якорей~~ —
   сделано (Fix 1–8, см. раздел «Аудит-фиксы 0.7.0: итоговое состояние»),
   ожидает ревью-вердиктов по Fix 4 v3 / Fix 2 / Fix 6 и коммита.
2. Оставшиеся средние фиксы из аудита (по убыванию приоритета):
   - тёмная тема: `applyDarkMode` шлёт `setTheme` только при
     `g_webviewReady` — если тёмный режим включён до готовности страницы,
     тема теряется (хранить признак и дослать при `previewPanelOnPageReady`);
   - `NPPN_FILESAVED` → `contentPipelineRenderOnDemand()` без гейта
     markdown/размера (форсит рендер любого буфера);
   - stale large-doc notice: `g_largeNoticeSent` не сбрасывается при
     переключении буферов A→B (content_pipeline.cpp);
   - `toFileUri` кодирование `#`/`%`/`?` в путях (webview2_controller.cpp);
   - `SCN_MODIFIED`-фильтр активной панели (события второй панели, когда
     активна первая);
   - `.MD`-регистр в `endsWithAscii` (npp_plugin_api.cpp);
   - restyle-лимит; `NPPN_LANGCHANGED` (не выключает подсветку при смене
     языка).
3. После фиксов: полная сборка x64+x86, полный ctest, деплой Release в
   `C:\Program Files\Notepad++\plugins\MarkdownNative\` (предупредить
   пользователя о UAC), живая проверка (клик чекбокса!), CHANGELOG,
   HANDOFF, коммит.
4. Ожидать ревью/мерж PR 1356 в upstream (notepad-plus-plus/nppPluginList).
   Инструменты: `build/plugins-admin/mdn-live/update_release_assets.ps1`,
   `patch_pl_hashes.py`, `check_pr1356.ps1` (диагностические, не коммитить).
   Периодическая автоматическая проверка статуса PR НЕ нужна (явное решение
   владельца, 2026-12-27).
5. Следующая версия 0.7.0 — работа по `docs/BACKLOG.md`: P0-пункты (шрифт,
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
