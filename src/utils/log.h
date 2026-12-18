// MarkdownNative — logging (log lives in the plugin config
// directory; disabled by default in Release).
#pragma once

#include <string>

namespace mn::utils {

class Log {
public:
    enum class Level { Info, Warn, Error };

    // Opens <dir>\MarkdownNative.log. Safe to call again (re-opens).
    static void init(const std::wstring& dir, bool enabled);
    static void shutdown();

    static void write(Level level, const std::string& msg);
    static void info(const std::string& msg) { write(Level::Info, msg); }
    static void warn(const std::string& msg) { write(Level::Warn, msg); }
    static void error(const std::string& msg) { write(Level::Error, msg); }

    static bool isEnabled();

private:
    static bool m_enabled;
};

} // namespace mn::utils
