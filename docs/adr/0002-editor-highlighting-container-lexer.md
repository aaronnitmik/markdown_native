# ADR-0002: Подсветка исходника — container-стилизация Scintilla (порт markdownHighlighting.scss)

Статус: принят (rev.2 — уточнение механизма по итогам живого краш-теста) ·
Дата: 2026-12-19

## Контекст

Подсветка должна показывать структуру Markdown прямо в редакторе,
выделяя заголовки и приглушая служебные символы.

Собранные факты (по vendored `third_party/npp/Scintilla.h`, N++ 8.7.5):

- `SCI_SETILEXER` (4033) есть; `SCI_SETLEXER` (4001) — нет.
- `SCLEX_*`-констант в vendored Scintilla.h **нет**; в Scintilla 5 числовых
  `SCLEX_*`-ID больше не существует вовсе. **`SCI_SETILEXER` принимает указатель
  `ILexer5*`** (создаётся Lexilla), а не числовой ID: передача туда числа
  (первая версия этого ADR предлагала `21` = SCLEX_CONTAINER из Scintilla 3/4)
  оставляет в контроле невалидный указатель. Пока по нему никто не звонит —
  работает; первый же виртуальный вызов по нему даёт 0xC0000005 и крах всего
  Notepad++. Воспроизведено: три пуска N++ 8.7.5 — одинаковый fault offset в
  Event Log; после перехода на настоящий ILexer5* краш исчез.
- `NPPM_CREATELEXER` (NPPMSG+110, Notepad_plus_msgs.h:898) — официальный путь
  плагина к Lexilla: возвращает `ILexer5*` по имени лексера (wchar_t*).
- `SCI_GETLEXER` (4002) в Scintilla 5 возвращает целочисленный object-id,
  непригодный для восстановления лексера; восстанавливать буфер надо
  `NPPM_CREATELEXER` по имени, снятому через `SCI_GETLEXERLANGUAGE` (4012,
  пишет **узкую** char-строку — не wchar_t).
- Container-механизм полностью доступен: `SCI_STARTSTYLING` (2032),
  `SCI_SETSTYLING` (2033), `SCI_GETENDSTYLED` (2028), `SCN_STYLENEEDED` (2000).
- Механизм External Lexer N++ (ILexer через `NPPM_MSGTOPLUGIN`/ExternalLexerPlugin
  API) требует заголовков/структур вне vendored набора — противоречит §19.3.

Прототип QuickLook показал: базовая стилизация заголовков/маркеров в живом N++
через `SCI_STARTSTYLING`/`SCI_SETSTYLING` работает.

## Решение

Реализовать подсветку как **container-стилизацию Scintilla** в плагине:

1. Для markdown-буфера: `NPPM_CREATELEXER(L"null")` → настоящий `ILexer5*`
   plain-текст лексера → `SCI_SETILEXER` с этим указателем. Lexilla-стилизации
   нет («null» не красит), стиль документа рисуем мы сами.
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
- Минусы: имя лексера "null" и `NPPM_CREATELEXER` требуют N++ ≥ 8.7 (на старых
  подсветка отключается с записью в лог); конфликт стилей с темой N++
  ограничен (стили не назначаются N++); восстановление исходного лексера буфера —
  по имени через `NPPM_CREATELEXER` (не по сохранённому указателю).
- Уходя от container-режима: если позже N++/Scintilla поменяет стиль-модель,
  подсветка мигрирует на новый механизм новым ADR.

## rev.3 (2026-12-27): расширенные слоты

Решение и механизм (container-стилизация, `SCI_STARTSTYLING`/`SCI_SETSTYLING`)
не меняются; таблица слотов расширена с 0–7 до 0–10 для подсветки
strikethrough, inline-кода, info-строки fence, GFM-таблиц и autolink
(backlog P1.1, жалобы N++ #10693, #17861, #12201, #8454).

| Слот | Константа | Назначение | Презентация |
|---|---|---|---|
| 8 | `kStyleStrikethrough` | текст внутри `~~…~~` | цвет emphasis + индикатор `INDIC_STRIKE` |
| 9 | `kStyleCodeInline` | инлайн-код в бэктиках | Consolas, цвет кода, БЕЗ фона (в отличие от блока) |
| 10 | `kStyleFenceInfo` | имя языка после маркера fence (```` ```js ````) | серый цвет, базовый кегль |

Зачёркивание: `SCI_STYLESETSTRIKE` в вендоренном `third_party/npp/Scintilla.h`
отсутствует, поэтому используется встроенный индикатор Scintilla
`INDIC_STRIKE` (4). Номер индикатора резервируется у Notepad++ через
`NPPM_ALLOCATEINDICATOR` (1 id, один раз при первом `applyPalette`), чтобы не
конфликтовать с хостом и другими плагинами. В `applyPalette` задаются
`SCI_INDICSETSTYLE(INDIC_STRIKE)` и `SCI_INDICSETFORE` (цвет emphasis);
в `restyleDocument` диапазоны kStyleStrikethrough перекрашиваются
`SCI_SETINDICATORCURRENT` + `SCI_INDICATORCLEARRANGE` (старые) +
`SCI_INDICATORFILLRANGE` (новые); при снятии стилизации —
`SCI_INDICATORCLEARRANGE`. Если `NPPM_ALLOCATEINDICATOR` недоступен, слот 8
всё равно красится цветом emphasis (без зачёркивания), в лог пишется ошибка.

Новые распознавания в однопроходном сканере (`markdown_styler.cpp`):
парные `~~…~~`; fence info-строка; GFM-таблица (строка-разделитель только из
`:` `-` `|` пробелов с ≥1 `|` и ≥1 `-`; строка над ней — заголовок, красится
`kStyleStrong` целиком без инлайн-разметки; данные — обычным inline-проходом);
bare-URL `http://`/`https://` до пробела/`<`/`>`/конца строки.
