// MDN: pipeline constants — MUST stay in sync with the C++ side. Ported from StackEdit editorSvc/markdownConversionSvc debounces.
export const kRenderDebounceMs = 25; // JS: parse & redraw after content arrives
export const kMeasureDebounceMs = 500; // JS: re-measure sections (if measured)
export const kScrollAnimMs = 100; // scroll animation duration (bezier-easing)
export const kScrollThrottleMs = 50; // scroll-sync throttle (500 w/ skipAnimation)
export const kScrollSettleMs = 100; // anti-loop settle window
export const kPreviewIgnoreAfterRefreshMs = 100; // ignore preview scroll after refresh
export const kAnchorScrollMs = 360; // anchor click scroll duration
export const kSelectionSaveDebounceMs = 50; // preview → editor selection transfer
