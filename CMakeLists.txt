cmake_minimum_required(VERSION 3.24)

project(MarkdownNative
    VERSION 0.6.11
    DESCRIPTION "WYSIWYG Markdown editor plugin for Notepad++ (StackEdit core port)"
    LANGUAGES CXX)

# =============================================================================
# Options
# =============================================================================

option(MDN_BUILD_TESTS "Build unit tests (requires GoogleTest; network on first configure)" ON)

# =============================================================================
# Global compile settings
# =============================================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# Vendored Notepad++ plugin interface headers.
set(MDN_NPP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/npp" CACHE INTERNAL "")

# Vendored WebView2 SDK headers.
# MDN: retry the find when the cached value is NOTFOUND — `if(NOT DEFINED …)`
# kept a stale NOTFOUND forever when the first configure ran before the
# headers were vendored (broke win-x64-release until manually overridden).
if(NOT MDN_WEBVIEW2_INCLUDE_DIR)
    # NOTE: envvar name has parentheses - must escape in CMake as $ENV{...} with
    # the whole name in braces, or CMake parses "PROGRAMFILES" as the var name.
    set(MDN_WEBVIEW2_VS_HINT "$ENV{PROGRAMFILES\(X86\)}/Microsoft Visual Studio/2022/Community/MSBuild/Microsoft/WebView2")
    find_path(MDN_WEBVIEW2_INCLUDE_DIR WebView2.h
        PATHS
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include"
            "${MDN_WEBVIEW2_VS_HINT}"
        NO_DEFAULT_PATH)
    unset(MDN_WEBVIEW2_VS_HINT)
endif()
# Not a hard requirement at configure time: the render panel falls back to a
# static "WebView2 SDK missing" message when headers are absent (MDN_HAS_WEBVIEW2).
if(MDN_WEBVIEW2_INCLUDE_DIR)
    message(STATUS "WebView2 SDK headers: ${MDN_WEBVIEW2_INCLUDE_DIR}")
else()
    message(WARNING "WebView2 SDK headers not found - the plugin will build WITHOUT the preview panel (static fallback only).")
endif()

# =============================================================================
# Static assertions about the plugin ABI (fail fast at build time)
# =============================================================================

if(NOT EXISTS "${MDN_NPP_INCLUDE_DIR}/PluginInterface.h")
    message(FATAL_ERROR "third_party/npp/PluginInterface.h is missing - vendor the Notepad++ headers first.")
endif()

# =============================================================================
# Target: MarkdownNative (the plugin DLL)
# =============================================================================

set(MDN_PLUGIN_OUTPUT_NAME "MarkdownNative")

add_library(MarkdownNative SHARED
    src/main/dllmain.cpp
    src/main/plugin.cpp
    src/npp/npp_plugin_api.cpp
    src/npp/doc_manager.cpp
    src/render/button_bar.cpp
    src/render/content_pipeline.cpp
    src/render/export_html.cpp
    src/render/external_launch.cpp
    src/render/link_click.cpp
    src/render/reader_window.cpp
    src/render/preview_panel.cpp
    src/render/smooth_scrolling.cpp
    src/render/scroll_sync.cpp
    src/render/status_bar.cpp
    src/render/toc_panel.cpp
    src/render/show_notice.cpp
    src/render/task_toggle.cpp
    src/render/task_toggle_command.cpp
    src/render/webview2_controller.cpp
    src/render/webview2_loader.cpp
    src/render/icons.cpp
    src/settings/settings_store.cpp
    src/highlight/editor_highlight.cpp
    src/highlight/fold_controller.cpp
    src/highlight/markdown_styler.cpp
    src/edit/html_to_markdown.cpp
    src/edit/paste_command.cpp
    src/edit/table_command.cpp
    src/edit/table_format.cpp
    src/utils/str.cpp
    src/utils/log.cpp
    src/utils/debounce.cpp
    src/utils/url_safety.cpp
    src/utils/dpi.cpp
    src/markdown/section_split.cpp
    src/markdown/heading_folding.cpp)

set_target_properties(MarkdownNative PROPERTIES
    OUTPUT_NAME ${MDN_PLUGIN_OUTPUT_NAME}
    PREFIX ""                    # MarkdownNative.dll; no "lib" prefix
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT

# Compile flags (MSVC): strict diagnostics.
target_compile_options(MarkdownNative PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /utf-8 /Zc:preprocessor>)

# Define for the resource script.
target_compile_definitions(MarkdownNative PRIVATE MDN_EXPORTS)

target_include_directories(MarkdownNative PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${MDN_NPP_INCLUDE_DIR})

# MDN: backlog P1.10 — ShellExecuteW for http/https link clicks and blocked
# external navigations lives in shell32 (CMake links it by default on Windows;
# spelled out explicitly because the security gate depends on it).
# MDN: §10 full — GDI+ (GraphicsPath icons for the ButtonBar and the N++
# toolbar button). Inbox on Win10/11, no new third-party dependency.
target_link_libraries(MarkdownNative PRIVATE shell32 gdiplus)

if(MDN_WEBVIEW2_INCLUDE_DIR)
    target_include_directories(MarkdownNative PRIVATE ${MDN_WEBVIEW2_INCLUDE_DIR})
    target_compile_definitions(MarkdownNative PRIVATE MDN_HAS_WEBVIEW2=1)
    # MDN: WebView2.h includes EventToken.h from the Windows SDK winrt layer.
    if(WIN32)
        get_filename_component(_win_sdk_root
            "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]" REALPATH)
        file(GLOB _win_sdk_versions RELATIVE "${_win_sdk_root}" "${_win_sdk_root}/Include/*")
        list(SORT _win_sdk_versions ORDER DESCENDING)
        list(GET _win_sdk_versions 0 _win_sdk_latest)
        target_include_directories(MarkdownNative PRIVATE
            "${_win_sdk_root}/Include/${_win_sdk_latest}/winrt"
            "${_win_sdk_root}/Include/${_win_sdk_latest}/cppwinrt")
        unset(_win_sdk_root)
        unset(_win_sdk_versions)
        unset(_win_sdk_latest)
    endif()
endif()

# Static runtime for a distributable plugin is already set on the
# MarkdownNative target; tests keep the default runtime to link against the
# prebuilt googletest from the local tree.

# Version resource.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/MarkdownNative.rc")
    target_sources(MarkdownNative PRIVATE resources/MarkdownNative.rc)
    target_include_directories(MarkdownNative PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
endif()

# =============================================================================
# Preview bundle (Node/esbuild, preview/ → resources/preview/) — optional at M0
# =============================================================================

# CMake target that builds the preview bundle when Node is available.
# MDN: previously only ran `node --version` (a placeholder), so a clean build
# never regenerated resources/preview/mdn-preview.js. `npm ci` must have run
# once in preview/; when node_modules is missing the target
# warns instead of failing the whole C++ build.
find_program(MDN_NODE_EXE node)
if(MDN_NODE_EXE)
    message(STATUS "Node found: ${MDN_NODE_EXE} - preview bundle target enabled")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/preview/node_modules")
        # MDN: custom targets are not part of `ALL` unless requested, so the
        # plugin build does not depend on Node/esbuild. Build explicitly:
        #   cmake --build --preset <preset> --target preview_bundle
        add_custom_target(preview_bundle
            COMMAND ${MDN_NODE_EXE} esbuild.config.mjs
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview
            COMMENT "Building preview bundle (preview/ -> resources/preview/)")
    else()
        message(WARNING "preview/node_modules not found - preview bundle target skipped (run npm ci in preview/).")
    endif()
else()
    message(WARNING "Node not found - preview bundle will be skipped (static preview HTML only).")
endif()

# Sources shared with tests (pure logic, no Notepad++ interop).
add_library(mdn_core STATIC
    src/utils/str.cpp
    src/utils/log.cpp
    src/utils/debounce.cpp
    src/utils/url_safety.cpp
    src/utils/dpi.cpp
    src/markdown/section_split.cpp
    src/markdown/heading_folding.cpp
    src/settings/settings_store.cpp
    src/highlight/markdown_styler.cpp
    src/edit/html_to_markdown.cpp
    src/edit/table_format.cpp
    src/render/export_html.cpp
    src/render/link_click.cpp
    src/render/smooth_scrolling.cpp
    src/render/show_notice.cpp
    src/render/task_toggle.cpp)
target_include_directories(mdn_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(mdn_core PUBLIC ${MDN_NPP_INCLUDE_DIR})
target_compile_options(mdn_core PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /utf-8>)
# MDN: settings_store.cpp uses Win32 profile APIs — link nothing extra, but it
# must see the Windows headers (included via windows.h in the source).

# =============================================================================
# Packaging: plugins/MarkdownNative/{DLL, loader, preview}
# =============================================================================

# MDN: version comes from the resource script (single source with About/CHANGELOG).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/MarkdownNative.rc")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/MarkdownNative.rc" _mdn_rc_text)
string(REGEX MATCH "VER_PRODUCTVERSION_STR[ \t]+\"([0-9]+\\.[0-9]+\\.[0-9]+)" _mdn_ver_match "${_mdn_rc_text}")
if(_mdn_ver_match)
    set(MDN_PACKAGE_VERSION "${CMAKE_MATCH_1}")
else()
    set(MDN_PACKAGE_VERSION "${PROJECT_VERSION}")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(MDN_PACKAGE_ARCH "x64")
else()
    set(MDN_PACKAGE_ARCH "x86")
endif()

set(MDN_PACKAGE_TARGET_ARGS
    -DMDN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
    -DMDN_DLL_FILE=$<TARGET_FILE:MarkdownNative>
    -DMDN_ARCH=${MDN_PACKAGE_ARCH}
    -DMDN_OUTPUT_DIR=${CMAKE_BINARY_DIR}/dist
    -DMDN_VERSION=${MDN_PACKAGE_VERSION})

add_custom_target(package
    COMMAND ${CMAKE_COMMAND} ${MDN_PACKAGE_TARGET_ARGS} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/package.cmake
    DEPENDS MarkdownNative
    COMMENT "Packaging MarkdownNative-${MDN_PACKAGE_VERSION}-${MDN_PACKAGE_ARCH}.zip")
if(TARGET preview_bundle)
    add_dependencies(package preview_bundle)
endif()

# =============================================================================
# Deployment helper
# =============================================================================

# The `dev_install` target copies the built DLL (and WebView2Loader.dll) to a
# local Notepad++ installation. Prefer scripts/dev_install.ps1 in daily work.
find_program(MDN_NPP_EXE notepad++)
if(MDN_NPP_EXE)
    message(STATUS "Notepad++ found: ${MDN_NPP_EXE}")
endif()

# =============================================================================
# Tests (GoogleTest, FetchContent — optional in offline environments)
# =============================================================================

if(MDN_BUILD_TESTS)
    include(FetchContent)
    # Offline fallback: MDN_GTEST_SOURCE_DIR pointing at a local googletest tree
    # (e.g. a vendored contrib copy). Takes precedence over the network fetch.
    if(DEFINED MDN_GTEST_SOURCE_DIR AND EXISTS "${MDN_GTEST_SOURCE_DIR}/CMakeLists.txt")
        message(STATUS "Using local googletest tree: ${MDN_GTEST_SOURCE_DIR}")
        add_subdirectory(${MDN_GTEST_SOURCE_DIR} ${CMAKE_BINARY_DIR}/googletest-build
            EXCLUDE_FROM_ALL)
    else()
        message(STATUS "Fetching googletest v1.14.0 (network required on first configure)")
        FetchContent_Declare(googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.14.0)
        FetchContent_MakeAvailable(googletest)
    endif()

    enable_testing()

add_executable(mdn_tests
    tests/cpp/test_str.cpp
        tests/cpp/test_sections.cpp
        tests/cpp/test_debounce.cpp
        tests/cpp/test_markdown_styler.cpp
        tests/cpp/test_html_to_markdown.cpp
        tests/cpp/test_auto_show.cpp
        tests/cpp/test_table_format.cpp
        tests/cpp/test_link_safety.cpp
        tests/cpp/test_task_toggle.cpp
        tests/cpp/test_export_html.cpp
        tests/cpp/test_show_notice.cpp
    tests/cpp/test_markdown_folding.cpp)
target_sources(mdn_tests PRIVATE
    # MDN: the command TU is linked into tests too — taskToggleShouldApply is
    # the pure decision table under test; the N++ entry points it references
    # (npp::isMarkdownBuffer / activeScintilla / sciSend) resolve to the same
    # stub TU the tests already ship with (test_npp_stubs.cpp).
    src/render/task_toggle_command.cpp
    tests/cpp/test_npp_stubs.cpp)
target_include_directories(mdn_tests PRIVATE ${MDN_NPP_INCLUDE_DIR})
    target_link_libraries(mdn_tests PRIVATE mdn_core gtest_main)
    target_compile_options(mdn_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /utf-8>)
    target_compile_definitions(mdn_tests PRIVATE MDN_TESTING)

    include(GoogleTest)
    # MDN: discover during ctest, not as a post-build step. A slow Windows
    # runner can exceed GoogleTestAddTests' default 5-second discovery timeout.
    gtest_discover_tests(mdn_tests
        DISCOVERY_TIMEOUT 30
        DISCOVERY_MODE PRE_TEST)

    # MDN: JS core tests (preview/test) in ctest when Node is available.
    # Run the two files directly (not `node --test`): the test-runner CLI
    # spawns child processes, which some sandboxed environments forbid.
    if(MDN_NODE_EXE)
        add_test(NAME preview_sections_js
            COMMAND ${MDN_NODE_EXE} test/sections.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        add_test(NAME preview_golden_js
            COMMAND ${MDN_NODE_EXE} test/golden.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        add_test(NAME preview_export_js
            COMMAND ${MDN_NODE_EXE} test/export_document.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        add_test(NAME preview_scroll_sync_js
            COMMAND ${MDN_NODE_EXE} test/scroll_sync.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: backlog P1.10 — link policy + sanitizer URL allowlist.
        add_test(NAME preview_url_safety_js
            COMMAND ${MDN_NODE_EXE} test/url_safety.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: audit fix — DOM-level sanitizer tests (unwrap XSS regression).
        add_test(NAME preview_sanitizer_dom_js
            COMMAND ${MDN_NODE_EXE} test/sanitizer_dom.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: M4 taskToggle — checkbox ordinal → UTF-8 byte offset mapping.
        add_test(NAME preview_task_toggle_js
            COMMAND ${MDN_NODE_EXE} test/task_toggle.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: audit fix 4/6 — incremental slug numbering + table wrapper
        # and align attributes (needs the DOM shim, node --test CLI mode).
        add_test(NAME preview_incremental_slug_js
            COMMAND ${MDN_NODE_EXE} --test test/incremental_slug.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        add_test(NAME preview_tables_js
            COMMAND ${MDN_NODE_EXE} --test test/tables.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: bugfix regression — the CSP meta dropped 'unsafe-inline' from
        # style-src and silently killed the host page inline <style> (the
        # preview rendered as bare HTML while every test stayed green).
        add_test(NAME preview_csp_policy_js
            COMMAND ${MDN_NODE_EXE} test/csp_policy.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
        # MDN: Fix 5 (review-ergo-5 blocker 2) — showNotice protocol channel.
        add_test(NAME preview_show_notice_js
            COMMAND ${MDN_NODE_EXE} test/show_notice.test.js
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/preview)
    endif()
endif()
