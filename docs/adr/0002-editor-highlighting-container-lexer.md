# ADR-0002: Подсветка исходника — container-стилизация Scintilla (порт markdownHighlighting.scss)

Статус: принят · Дата: 2026-12-19 (предложен и подтверждён в тот же день)

## Контекст

Подсветка должна показывать структуру Markdown прямо в редакторе,
выделяя заголовки и приглушая служебные символы.

Собранные факты (по vendored `third_party/npp/Scintilla.h`, N++ 8.7.5):

- `SCI_SETILEXER` (4033) есть; `SCI_SETLEXER` (4001) — нет.
- `SCLEX_*`-констант в vendored Scintilla.h **нет** — Notepad++ держит собственный
  набор лексеров в исходниках N++, недоступный плагинам через эти заголовки.
  Конкретно `SCLEX_CONTAINER` в заголовках отсутствует; его стандартное значение
  в upstream Scintilla — `21` (фиксируем как константу проекта с комментарием-ссылкой).
- Container-механизм полностью доступен: `SCI_STARTSTYLING` (2032),
  `SCI_SETSTYLING` (2033), `SCI_GETENDSTYLED` (2028), `SCN_STYLENEEDED` (2000).
- Механизм External Lexer N++ (ILexer через `NPPM_MSGTOPLUGIN`/ExternalLexerPlugin
  API) требует заголовков/структур вне vendored набора — противоречит §19.3.

Прототип QuickLook показал: базовая стилизация заголовков/маркеров в живом N++
через `SCI_STARTSTYLING`/`SCI_SETSTYLING` работает.

## Решение

Реализовать подсветку как **container-стилизацию Scintilla** в плагине:

1. Для markdown-буфера: `SCI_SETILEXER(SCLEX_CONTAINER=21)` — Scintilla перестаёт
   стилизовать документ сам и шлёт `SCN_STYLENEEDED`; стиль документа рисуем мы.
2. Парсер-стилизатор: собственный сканер строк (порт логики
   `markdownHighlighting.scss` StackEdit — те же категории: heading, emphasis,
   strong, code, quote, list-marker, link, table), однопроходный, на C++.
   - Стили назначаем через `SCI_STARTSTYLING` + `SCI_SETSTYLING`.
   - Пофайловые стили: набор стилевых слотов фиксирован (0–7), цвета —
     `SCI_STYLESETFORE`/`SCI_STYLESETBACK`/`SCI_STYLESETSIZE`/`SCI_STYLESETBOLD`.
3. Триггеры рестилизации: `SCN_STYLENEEDED`, `NPPN_BUFFERACTIVATED`,
   `NPPN_WORDSTYLESUPDATED` (темы N++), `NPPN_LANGCHANGED`, debounce
   по `SCN_MODIFIED` (конвейер уже есть — kEditorChangeDebounceMs).
4. Не-markdown буферы не трогаем: перехват только при
   `npp::isMarkdownBuffer()`; при переключении на другой буфер —
   `SCI_CLEARDOCUMENTSTYLE` не выполняем (буфер сохраняет свою обычную
   лексер-подсветку N++).

Визуальная модель (по StackEdit `markdownHighlighting.scss`):

| Категория | Презентация |
|---|---|---|
| heading | размер 4→8pt+, bold, синий (#333) |
| strong (`**`) | bold |
| emphasis (`*`) | italic |
| inline code / fence | моно, фон #f0f0f0 |
| quote (`> `) | серый текст |
| list marker (`- `, `1. `) | серый |
| markdown-разметка | серый (как у StackEdit «служебные символы серым») |

Цвета читаем из `NPPM_GETDARKMODECOLORS` / дефолтов темы N++ (light/dark),
`NPPN_DARKMODECHANGED` / `NPPN_WORDSTYLESUPDATED` → перекраска.

## Альтернативы

- **Встроенный markdown-лексер N++** (L_MARKDOWN в N++ ≥ 8.x): красит только
  маркеры, не меняет размер заголовков (нет «почти-WYSIWYG»), и управляющий
  N++ лексер конфликтует с нашим перехватом. Отвергнуто.
- **External Lexer API N++**: требует не-vendored заголовки/структуры →
  потребует дополнительных заголовков. Отвергнуто.
- **Скрытие маркеров** (markdown-hidden-style «как в StackEdit»): impossible
  в Scintilla без сжатия позиции текста; избыточно для v1. Отложено.

## Последствия

- Плюсы: полный контроль вида «почти-WYSIWYG» в исходнике; без внешних
  зависимостей; работает на x86/x64.
- Минусы: SCLEX_CONTAINER=21 — константа вне vendored заголовков (зафиксирована
  в ADR со ссылкой на upstream Scintilla); конфликт стилей с темой N++
  ограничен (стили не назначаются N++).
- Уходя от container-режима: если позже N++/Scintilla поменяет стиль-модель,
  подсветка мигрирует на новый механизм новым ADR.
