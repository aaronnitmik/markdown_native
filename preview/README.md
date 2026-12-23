# Ядро превью MarkdownNative

Панель WebView2 загружает [HTML-страницу](../resources/preview/index.html) и бандл
`mdn-preview.js`. За исходный текст и границы секций отвечает C++.

- [api.js](src/api.js) описывает сообщения между плагином и WebView2.
- [main.js](src/main.js) принимает документ, применяет тему и синхронизирует прокрутку.
- [utf8_offsets.js](src/core/utf8_offsets.js) переводит байтовые границы UTF-8 в индексы строк JavaScript.
- [section_pipeline.js](src/core/section_pipeline.js) сравнивает секции по хешам, преобразует Markdown в HTML, очищает его и обновляет DOM.

Из каталога `preview` с Node.js 20 и npm:

```powershell
npm ci          # один раз
npm run build   # → ../resources/preview/mdn-preview.js
npm test        # golden + unit
```

Сборка всего плагина и установка описаны в [основном README](../README.md).
Основа ядра — [StackEdit](https://github.com/benweet/stackedit), лицензия [Apache-2.0](../LICENSE).
