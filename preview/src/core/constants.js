// MDN: pipeline constants — MUST stay in sync with the C++ side. Ported from StackEdit editorSvc/markdownConversionSvc debounces.
// MDN: kScrollAnimMs is part of the documented §5 contract (StackEdit value)
// but intentionally UNUSED here: scroll sync applies the target with an
// instant window.scrollTo (no bezier animation). kAnchorScrollMs IS used:
// anchor links ("#heading") in the preview scroll with a 360 ms ease-out
// animation (main.js). kScrollSettleMs is enforced on the C++ side
// (scroll_sync.cpp). See docs/CHANGELOG.md (Unreleased).
export const kRenderDebounceMs = 25; // JS: parse & redraw after content arrives
export const kMeasureDebounceMs = 500; // JS: re-measure sections (if measured)
export const kScrollAnimMs = 100; // scroll animation duration (bezier-easing) — unused: instant scrollTo
export const kScrollThrottleMs = 50; // scroll-sync throttle (500 w/ skipAnimation) — JS preview→editor leg
export const kScrollSettleMs = 100; // anti-loop settle window — enforced in C++ (scroll_sync.cpp)
export const kPreviewIgnoreAfterRefreshMs = 100; // ignore preview scroll after refresh
export const kAnchorScrollMs = 360; // anchor click scroll duration (main.js, ease-out)
export const kSelectionSaveDebounceMs = 50; // preview → editor selection transfer
