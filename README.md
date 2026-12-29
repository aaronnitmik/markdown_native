# MarkdownNative

MarkdownNative adds a live Markdown preview and source highlighting to Notepad++.
Edit plain text in the usual Notepad++ tab and see the formatted document in a
dockable panel. Scroll either pane to follow the same section in the other.

[Download for Windows](https://github.com/aaronnitmik/markdown_native/releases) · [Changelog](docs/CHANGELOG.md)

## Installation

Use Windows 10 or 11, Notepad++ 8.4 or later and the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
For source highlighting, use Notepad++ 8.7 or later.

1. Check **? → About Notepad++** and download the ZIP matching **Notepad++**:
   `x64` for 64-bit or `x86` for 32-bit, regardless of your Windows architecture.
2. Close all Notepad++ windows. Create `plugins\MarkdownNative` next to
   `notepad++.exe` and extract the ZIP contents into that folder. The plugin
   DLL should be at `plugins\MarkdownNative\MarkdownNative.dll`, alongside
   `WebView2Loader.dll` and the `preview` folder. For 0.6.10, extract into
   `plugins` instead because that ZIP already contains the `MarkdownNative` folder.
3. Restart Notepad++, open a Markdown file and press **Ctrl+Alt+P** if the
   preview is hidden.

## Using the plugin

Open **Plugins → MarkdownNative** to access these commands:

| Command | Default shortcut | Effect |
| --- | --- | --- |
| Show Preview Panel | Ctrl+Alt+P | Show or hide the preview. Notepad++ remembers the choice across restarts. |
| Highlight Markdown in This File | Ctrl+Alt+M | Override automatic source highlighting for this file, independently of the preview. |
| Synchronized Scrolling | — | Switch between linked and independent scrolling. |
| Paste HTML as Markdown | — | Insert clipboard HTML converted to Markdown. |
| Show Preview Automatically | — | Open the panel whenever a Markdown file becomes active. |
| Format Markdown Table | — | Align the columns and padding of the GFM table under the caret. |
| Export as HTML... | — | Save the current render as a standalone HTML file. |
| Print Rendered Document... | — | Print the rendered document via the system print dialog. |
| Fold by Headings | — | Collapse document sections by heading in the editor. |
| Smooth Scrolling in Preview | — | Animated wheel scrolling in the preview panel. |
| About | — | Show the installed plugin version. |

Source highlighting is automatic for `.md`, `.markdown`, `.mdown` and `.mkd`
files. To preview Markdown in a `.txt` file, just open the panel. Press
**Ctrl+Alt+M** to highlight the source as well. You can reassign shortcuts in
**Settings → Shortcut Mapper**.

The preview supports tables, fenced code, footnotes, definition lists and emoji.
It updates changed sections as you type. **For documents over 2 MiB, save the
file to refresh the preview.** Editing, undo and file management stay in Notepad++.

### Finding text

Use Notepad++'s native **Find/Replace** (**Ctrl+F**); it searches the Markdown
source and works the same whether focus is in the editor or in the preview
panel. The preview has no search of its own: WebView2 browser accelerator keys
are disabled so the find bar never competes with Notepad++'s Find, and there is
only one find mechanism.

## Building from source

Use Visual Studio 2022 with the Desktop development with C++ workload, CMake
3.25+ (preset schema 6), Node.js 20 and npm. Run from the repository root:

```powershell
npm --prefix preview ci
cmake --preset win-x64-release
cmake --build --preset win-x64-release
ctest --preset win-x64-release
cmake --build --preset win-x64-release --target package
```

The `package` target builds the preview bundle and writes an installable ZIP
to `build/win-x64-release/dist/`. For 32-bit Notepad++, substitute
`win-x86-release` throughout. Both architectures also have `debug` presets.

CTest runs the C++ and JavaScript tests. CMake fetches GoogleTest on first
configuration unless you pass `-DMDN_GTEST_SOURCE_DIR=C:/path/to/googletest`.
To rebuild only the preview, run `npm --prefix preview run build`.

## License

[Apache-2.0](LICENSE). The preview adapts the rendering approach and code from
[StackEdit](https://github.com/benweet/stackedit). Ported files retain attribution.
