// MDN: audit fix — the inline bootstrap script moved out of index.html into
// this file so the CSP can drop 'unsafe-inline' from script-src entirely
// (inline event handlers injected via the sanitizer bypass would otherwise
// still execute). Loaded by index.html AFTER mdn-preview.js.
(() => {
  // MDN: bridge for the core — chrome.webview in WebView2, console fallback
  // for local debugging (file:// open in a normal browser).
  const bridge = {
    postMessage(json) {
      if (window.chrome && chrome.webview) {
        chrome.webview.postMessage(json);
      } else {
        console.log('[mdn-preview]', json);
      }
    },
  };
  // MDN: default theme light; the host sends setTheme via WebMessage after
  // boot. prefers-color-scheme is respected when no message has arrived yet.
  if (window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches) {
    document.documentElement.dataset.theme = 'dark';
  }
  window.mdnPreview.boot(document.getElementById('mdn-preview-content'), bridge, {
    theme: document.documentElement.dataset.theme,
  });
  // MDN: status bar update hook (StackEdit StatusBar behavior).
  window.mdnPreviewStatus = (mdText, htmlStats) => {
    const md = document.getElementById('mdn-status-md');
    const html = document.getElementById('mdn-status-html');
    if (md && mdText) md.textContent = mdText;
    if (html && htmlStats) html.textContent = htmlStats;
  };
})();
