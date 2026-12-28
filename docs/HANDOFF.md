# Handoff: MarkdownNative 0.7.0 (audit fixes in progress)

Дата последнего обновления: 2026-12-28 03:06 (Europe/Moscow).
Этот файл — краткая точка восстановления состояния для продолжения работы
после потери контекста. Читай его вместе с AGENTS.md до начала действий.

## Текущее состояние Git

- Ветка: `main`, HEAD `ce556df` (2026-12-28, запушен в origin).
- Рабочее дерево: HANDOFF.md — этот апдейт.

## Очистка orphaned/temp (2026-12-28 03:24)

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

## Дальнейшие действия

1. ~~Аудит-фиксы XSS / WebView2 race / taskToggle / дубликаты якорей~~ —
   сделано (см. выше), ожидает коммита.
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
