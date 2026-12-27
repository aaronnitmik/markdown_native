// MarkdownNative — standalone HTML export helpers (backlog P1.4).
// Pure logic: default export file name, request/response JSON handling and
// the UTF-8 file writer. No WebView2/Notepad++ dependencies (unit-tested).
#pragma once

#include <string>

namespace mn::render {

// Default save-dialog path for exporting the active buffer: the buffer's
// directory + file stem + ".html". An empty path (untitled buffer) yields
// L"Untitled.html". Only the last extension is replaced (a.md -> a.html,
// a.markdown -> a.html, a -> a.html; dots in directory names are ignored).
std::wstring defaultExportName(const std::wstring& bufferPath);

// C++ -> JS: {"type":"requestExport","v":1}
std::string buildRequestExportJson();

// Parses a JS -> C++ exportHtml message:
// {"type":"exportHtml","v":1,"html":"..."}.
// Returns true and fills outHtml only for a well-formed message of that type
// with protocol version 1. JSON string escapes (including \uXXXX and
// surrogate pairs) are decoded to UTF-8.
bool parseExportHtmlMessage(const std::string& json, std::string& outHtml);

// Writes UTF-8 HTML to path (binary, no BOM, truncates an existing file).
bool writeExportFile(const std::wstring& path, const std::string& html);

} // namespace mn::render
