// MarkdownNative — debounce helper.
// The UI code owns the timer pump: `call()` records a pending event, `tick()`
// (invoked from the owner's timer) fires the callback once the quiet period
// has elapsed. Pure logic — unit-testable with an injected clock.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>

namespace mn::utils {

class Debounce {
public:
    using Clock = std::function<int64_t()>; // milliseconds

    explicit Debounce(int64_t quietMs, std::function<void()> fn,
                      Clock now = defaultClock)
        : m_quietMs(quietMs), m_fn(std::move(fn)), m_now(std::move(now)) {}

    // Register an event: pushes the deadline forward.
    void call() {
        m_pending = true;
        m_lastCallMs = m_now();
    }

    // Called by the owner's timer: fires when quiet period has elapsed.
    void tick() {
        if (!m_pending) {
            return;
        }
        if (m_now() - m_lastCallMs >= m_quietMs) {
            m_pending = false;
            if (m_fn) {
                m_fn();
            }
        }
    }

    // Fire immediately if pending (used on buffer switch / shutdown flush).
    void flush() {
        if (m_pending) {
            m_pending = false;
            if (m_fn) {
                m_fn();
            }
        }
    }

    // Drop the pending event without firing (large-file pause / shutdown).
    void cancel() { m_pending = false; }

    bool pending() const { return m_pending; }

    static int64_t defaultClock() {
        return static_cast<int64_t>(GetTickCount64());
    }

private:
    int64_t m_quietMs;
    std::function<void()> m_fn;
    Clock m_now;
    bool m_pending = false;
    int64_t m_lastCallMs = 0;
};

} // namespace mn::utils
