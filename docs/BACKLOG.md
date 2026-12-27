# Backlog — MarkdownNative

Приоритеты: **P0** — критично для следующей версии; **P1** — важно; **P2** — желательно.
Пункт считается готовым только по DoD из AGENTS.md §15 (сборка, тесты, CHANGELOG,
HANDOFF). Каждому пункту при взятии в работу — свой commit/PR по §16.

## P0 — план следующей версии (0.7.0)

### 1. Настройка шрифта превью

Выбор шрифта в шапке окна Markdown Preview:

- Комбобокс (или диалог) со списком установленных в системе шрифтов
  (`EnumFontFamiliesEx`) + выбор начертания/размера.
- Выбранный шрифт применяется к превью немедленно и сохраняется в INI
  (настройка `preview.font`, `preview.fontSize`).
- Кнопка «Reset to default» возвращает шрифт StackEdit-токен
  (базовый кегль 18px, §10 AGENTS.md).
- Статус-полоса не меняется.

### 2. Масштаб превью

Отображение и выбор масштаба в шапке окна Markdown Preview:

- Индикатор масштаба в шапке (например, «100%»), при клике — меню с вариантами
  50%/75%/100%/125%/150%/200% и пунктом Reset.
- Управление: Ctrl+колесо мыши над превью (стандартный жест N++-аудитории),
  Ctrl+0 — сброс, Ctrl+= / Ctrl+- — шаг ±10%.
- Реализация: CSS `zoom` или `font-size` на корне превью (не WebView2 zoom-
  API, чтобы не ломать scroll-sync и координаты секций).
- Значение сохраняется в INI (`preview.zoom`), применяется при открытии панели
  и переживает перезапуск N++.
- Требование: zoom не должен влиять на scroll-sync и section-границы без
  пересчёта замеров; идиоматично — CSS zoom + явный re-measure
  (`kMeasureDebounceMs`) после смены масштаба.

### 3. Кнопки управления превью в UI

Отображение окна Markdown Preview и включения/выключения самого превью
(в редакторе) кнопками:

- Кнопка в шапке панели «Показать/Скрыть панель» (toggle visibility): повтор
  команды меню «Toggle Preview» (существующий пункт, хоткей Ctrl+Alt+P).
- Кнопка «Включить/Выключить превью» (enable/disable live rendering для
  текущего буфера): включает/выключает рендеринг без закрытия панели; в
  выключенном состоянии панель показывает placeholder «Preview disabled».
- Кнопки не должны дублировать нативные команды N++ (Find/Replace и т.д. —
  §3 AGENTS.md).

## P1 — по анализу частых use cases и требований markdown-редакторов

Анализ источников (декабрь 2026):

- GitHub issues Typora (`typora/typora-issues`, топ по реакциям 👍);
- GitHub issues Notepad++ core (`notepad-plus-plus/notepad-plus-plus`, поиск
  «markdown» в заголовках);
- PR конкурентов в `notepad-plus-plus/nppPluginList` (MarkdownSeek,
  MarkdownReader, Markdown Features, Markdown with Mermaid, MermaidViewer,
  Markdown Table Editor, NppTextFX2, NppFoldTail — формулировки их feature
  list = проверенный спрос);
- дорожная карта AGENTS.md §17 (что уже покрыто нашими M0–M7).

В порядке убывания приоритета:

1. **Качество подсветки исходника** — самый частый запрос в экосистеме N++:
   нативная markdown-подсветка вместо UDL (#16802, закрыт как duplicate —
   запросов-дублей много), Lexilla-подсветка «как в Notepad4» (#15897),
   strikethrough `~~..~~` без стиля (#10693), кликабельные ссылки с
   markdown-форматированием (#8454), смешанные языки в code-fence
   (```cs / ```C# — #17861), отдельные стили inline-code и code-block
   (#12201), поломка UDL на «сырых» логах (#18204). Наш ответ — M5: контейнер
   -лексер (ADR-0002) с полным портом `markdownHighlighting.scss`, Prism-
   алиасы для fence-языков, корректные стили для всех конструкций
   default-пресета.
2. **Фолдинг по заголовкам** — «code folding for # title blocks» (#18016,
   #11804, superuser- thread с 2013 г.); конкурент NppFoldTail добавил
   Markdown heading folding в 0.11.0 — спрос подтверждён. Наш ответ: фолдинг
   секций в контейнер-лексере (ADR-0002) + уже готовая TOC-панель.
3. **Автопоказ превью по расширению файла** — MermaidViewer: «Automatically
   show preview window (configured by file extension)». Легко для нас:
   по открытию markdown-буфера показывать панель (настройка, default off).
4. **Экспорт и печать** — Typora-категория «export to PDF/HTML/docx»; у
   конкурентов: HTML export with outline, PDF export. Наш ответ: M6 HTML
   export (есть в дорожной карте) + печать/PDF через print-диалог WebView2
   (без Pandoc и облачных экспортов — граница §3).
5. **Mermaid и другие диаграммы** — 4 из 8 последних markdown-плагинов N++
   рекламируют Mermaid как главную фичу; Typora #1138 (126 👍) — ещё
   nomnoml, plantuml, graphviz, wavedrom, ECharts. У нас mermaid 8.9 в
   default-пресете (M6); кандидат в P1.1 — расширение набора форматов.
6. **Точность scroll-sync** — жалобы на «drift» в VS Code-плагинах; конкурент
   Markdown Features 1.1.1 чинил «two small scrolling problems» дважды за
   минор. Наш посекционный механизм (M2) надо держать эталонным: тесты на
   интерполяцию, анти-петли, поведение при resize/zoom.
7. **Reader / read-only режим** — Typora #710 (62 👍); конкурент
   MarkdownReader: «reading mode that renders the document in place of the
   editor». Наша адаптация — плавающее окно (§10 AGENTS.md), уже в плане M5+;
   усилить: read-only флаг для исходника в reader mode.
8. **Инструменты таблиц** — целый сегмент плагинов: Markdown Table Editor
   11.x (переформатирование/выравнивание GEM-таблиц), NppTextFX2 «Line up
   multiple lines by (|) Markdown table». У нас table reformat в §11 (M3);
   проверить покрытие: выравнивание по разделителю, паддинг, перенос
   заголовка, сортировка строк — дополнить чего не хватает.
9. **Вставка rich-text/HTML как Markdown** — частый use case у Typora/Obsidian
   (paste from browser → markdown). Реализация: перехват вставки в
   markdown-буфере, конвертация HTML→md, undo-атомарно. Кандидат на ADR
   (меняет поведение редактирования).
10. **Безопасность ссылок и HTML** — конкурент Markdown Features закрыл два
    security issue: «Follow Link could run programs» и «markdown file could
    open web pages by itself». Для нас: `ShellExecute` только для http/https,
    санитизация уже обязательна (§5.2), автозапуск внешних протоколов —
    запрет.
11. **Поиск внутри превью** — у WebView2 есть нативный Ctrl+F; решить:
    включить в превью (browser find) или явно задокументировать Find/Replace
    N++ как единственный механизм (§3) для исходника. Низкая цена, низкий
    риск.

## P2 — идеи (отложенные)

- Пер-пресетная настройка шрифта/масштаба (профили).
- Multi-preview (несколько независимых панелей для разных буферов).
- Эмодзи-пикер для задач (task-list quick insert).
- Списки литературы (citations) — вне области применения.
- Автосейв-экспорт HTML (live-файл рядом с .md, обновляется с debounce
  превью) — для «отдать коллеге» без ручного экспорта.

## Ссылки

- ADR-0001 — StackEdit как blueprint.
- ADR-0002 — Container lexer для подсветки исходника.
- npp-plugin-list PR: https://github.com/notepad-plus-plus/nppPluginList/pull/1356
- Источники анализа P1 (выборка):
  - Typora: https://github.com/typora/typora-issues (топ по реакциям)
  - Notepad++ core: #16802, #15897, #10693, #8454, #17861, #12201, #18016, #11804
  - nppPluginList PR конкурентов: #1337, #1223, #1353, #1352, #1264, #1187, #1267
