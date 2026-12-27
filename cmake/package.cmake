# MDN: stages a distributable plugin zip.
# Invoked by the `package` target:
#   cmake -P cmake/package.cmake -DMDN_SOURCE_DIR=... -DMDN_DLL_FILE=...
#         -DMDN_ARCH=x64 -DMDN_OUTPUT_DIR=... -DMDN_VERSION=...

foreach(required IN ITEMS MDN_SOURCE_DIR MDN_DLL_FILE MDN_ARCH MDN_OUTPUT_DIR MDN_VERSION)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "package.cmake: ${required} is not set")
    endif()
endforeach()

set(bundle "${MDN_SOURCE_DIR}/resources/preview/mdn-preview.js")
if(NOT EXISTS "${bundle}")
    message(FATAL_ERROR
        "Preview bundle missing: ${bundle}. Run `npm ci && npm run build` in preview/ "
        "before packaging (or the preview_bundle target).")
endif()

set(loader "${MDN_SOURCE_DIR}/third_party/webview2/loader/${MDN_ARCH}/WebView2Loader.dll")
if(NOT EXISTS "${loader}")
    message(FATAL_ERROR "WebView2Loader.dll not found for ${MDN_ARCH}: ${loader}")
endif()

file(MAKE_DIRECTORY "${MDN_OUTPUT_DIR}")
set(stage "${MDN_OUTPUT_DIR}/stage")
file(REMOVE_RECURSE "${stage}")
file(MAKE_DIRECTORY "${stage}/MarkdownNative/preview")
file(MAKE_DIRECTORY "${stage}/MarkdownNative/docs")

# MDN: require the DLL matching the requested architecture.
if(NOT EXISTS "${MDN_DLL_FILE}")
    message(FATAL_ERROR "Built plugin DLL not found: ${MDN_DLL_FILE}")
endif()

file(COPY "${MDN_DLL_FILE}" DESTINATION "${stage}/MarkdownNative")
file(COPY "${loader}" DESTINATION "${stage}/MarkdownNative")
file(COPY "${MDN_SOURCE_DIR}/resources/preview/index.html"
          "${MDN_SOURCE_DIR}/resources/preview/mdn-preview.js"
     DESTINATION "${stage}/MarkdownNative/preview")
file(COPY "${MDN_SOURCE_DIR}/README.md"
          "${MDN_SOURCE_DIR}/LICENSE"
     DESTINATION "${stage}/MarkdownNative")
file(COPY "${MDN_SOURCE_DIR}/docs/CHANGELOG.md"
     DESTINATION "${stage}/MarkdownNative/docs")

set(zip "${MDN_OUTPUT_DIR}/MarkdownNative-${MDN_VERSION}-${MDN_ARCH}.zip")
file(REMOVE "${zip}")

execute_process(
    # Plugins Admin creates the plugin directory itself.
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${zip}" --format=zip
            MarkdownNative.dll WebView2Loader.dll
            preview/index.html preview/mdn-preview.js
            README.md LICENSE docs/CHANGELOG.md
    WORKING_DIRECTORY "${stage}/MarkdownNative"
    RESULT_VARIABLE tar_result)
if(NOT tar_result EQUAL 0)
    message(FATAL_ERROR "Failed to create archive: ${zip}")
endif()

# Check the actual archive in both CI and release builds.
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar tf "${zip}"
    OUTPUT_VARIABLE entries COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\r" "" entries "${entries}")
string(REPLACE "\n" ";" entries "${entries}")
foreach(entry IN LISTS entries)
    if(entry MATCHES "/$")
        message(FATAL_ERROR
            "Plugins Admin package must not contain explicit directory entries: "
            "${entry}: ${zip}")
    endif()
endforeach()
foreach(required IN ITEMS MarkdownNative.dll WebView2Loader.dll preview/index.html preview/mdn-preview.js)
    list(FIND entries "${required}" index)
    if(index EQUAL -1)
        message(FATAL_ERROR "Plugins Admin package missing ${required}: ${zip}")
    endif()
endforeach()
file(REMOVE_RECURSE "${stage}")
message(STATUS "Packaged: ${zip}")
