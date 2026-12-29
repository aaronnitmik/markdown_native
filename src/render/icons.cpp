// MDN: §10 full implementation — vector icon drawing (see icons.h).
#include "render/icons.h"

#include <gdiplus.h>

#include "utils/log.h"

namespace mn::render {
namespace {

// GDI+ token; started lazily on the UI thread, never shut down (the plugin
// paints until process exit; NPPN_SHUTDOWN ordering is not guaranteed and a
// GdiplusShutdown between the last paint and DLL unload would crash it).
ULONG_PTR g_gdiplusToken = 0;
bool g_gdiplusTried = false;
bool g_gdiplusOk = false;

void buildIconPath(Gdiplus::GraphicsPath& path, IconId id) {
    // Design grid: 24×24 (material icons), stroke weight 1.8, round caps.
    // All paths built with AddLine/AddArc on this grid; the caller scales.
    using namespace Gdiplus;
    const REAL w = 1.8f; // pen width on the 24-grid
    (void)w; // pen width applied by the callers; paths are pure geometry
    switch (id) {
    case IconId::PanelToggle:
        // Split view: rounded rect + central vertical divider.
        path.AddLine(3.5f, 6.6f, 20.5f, 6.6f);
        path.AddLine(20.5f, 6.6f, 20.5f, 17.4f);
        path.AddLine(20.5f, 17.4f, 3.5f, 17.4f);
        path.AddLine(3.5f, 17.4f, 3.5f, 6.6f);
        path.AddLine(12.0f, 6.6f, 12.0f, 17.4f);
        break;
    case IconId::ReaderMode: {
        // Open book: two page outlines + spine.
        path.AddLine(12.0f, 6.2f, 9.6f, 4.9f);
        path.AddLine(9.6f, 4.9f, 4.4f, 4.9f);
        path.AddLine(4.4f, 4.9f, 4.4f, 18.7f);
        path.AddLine(4.4f, 18.7f, 9.6f, 18.7f);
        path.AddLine(9.6f, 18.7f, 12.0f, 20.0f);
        path.AddLine(12.0f, 20.0f, 14.4f, 18.7f);
        path.AddLine(14.4f, 18.7f, 19.6f, 18.7f);
        path.AddLine(19.6f, 18.7f, 19.6f, 4.9f);
        path.AddLine(19.6f, 4.9f, 14.4f, 4.9f);
        path.AddLine(14.4f, 4.9f, 12.0f, 6.2f);
        break;
    }
    case IconId::FocusMode:
        // Crosshair: circle + four ticks.
        path.AddArc(8.6f, 8.6f, 6.8f, 6.8f, 0.0f, 360.0f);
        path.AddLine(12.0f, 3.5f, 12.0f, 6.5f);
        path.AddLine(12.0f, 17.5f, 12.0f, 20.5f);
        path.AddLine(3.5f, 12.0f, 6.5f, 12.0f);
        path.AddLine(17.5f, 12.0f, 20.5f, 12.0f);
        break;
    case IconId::ScrollSync:
        // Two opposite arrows.
        path.AddLine(7.5f, 19.5f, 7.5f, 5.5f);
        path.AddLine(7.5f, 5.5f, 5.0f, 8.0f);
        path.AddLine(7.5f, 5.5f, 10.0f, 8.0f);
        path.AddLine(16.5f, 4.5f, 16.5f, 18.5f);
        path.AddLine(16.5f, 18.5f, 14.0f, 16.0f);
        path.AddLine(16.5f, 18.5f, 19.0f, 16.0f);
        break;
    case IconId::StatusBar:
        // Text lines + bold bottom line (the statistics strip).
        path.AddLine(4.0f, 6.2f, 20.0f, 6.2f);
        path.AddLine(4.0f, 10.1f, 20.0f, 10.1f);
        path.AddLine(4.0f, 14.0f, 15.0f, 14.0f);
        path.AddLine(4.0f, 17.7f, 20.0f, 17.7f);
        break;
    case IconId::Toc:
        // Indented heading lines.
        path.AddLine(4.5f, 6.5f, 6.5f, 6.5f);
        path.AddLine(9.5f, 6.5f, 19.5f, 6.5f);
        path.AddLine(4.5f, 12.0f, 6.5f, 12.0f);
        path.AddLine(9.5f, 12.0f, 17.0f, 12.0f);
        path.AddLine(4.5f, 17.5f, 6.5f, 17.5f);
        path.AddLine(9.5f, 17.5f, 19.5f, 17.5f);
        break;
    case IconId::ExportHtml:
        // Down arrow onto a base line.
        path.AddLine(12.0f, 4.0f, 12.0f, 14.0f);
        path.AddLine(12.0f, 14.0f, 8.5f, 10.5f);
        path.AddLine(12.0f, 14.0f, 15.5f, 10.5f);
        path.AddLine(5.0f, 17.5f, 19.0f, 17.5f);
        break;
    case IconId::Print:
        // Printer outline.
        path.AddLine(7.0f, 8.0f, 7.0f, 4.5f);
        path.AddLine(7.0f, 4.5f, 17.0f, 4.5f);
        path.AddLine(17.0f, 4.5f, 17.0f, 8.0f);
        path.AddLine(4.5f, 8.0f, 19.5f, 8.0f);
        path.AddLine(19.5f, 8.0f, 19.5f, 14.5f);
        path.AddLine(19.5f, 14.5f, 4.5f, 14.5f);
        path.AddLine(4.5f, 14.5f, 4.5f, 8.0f);
        path.AddLine(8.0f, 14.5f, 8.0f, 19.5f);
        path.AddLine(8.0f, 19.5f, 16.0f, 19.5f);
        path.AddLine(16.0f, 19.5f, 16.0f, 14.5f);
        break;
    }
}

void strokePath(Gdiplus::Graphics& g, Gdiplus::GraphicsPath& path,
                int left, int top, int size, COLORREF color, float penWidth) {
    using namespace Gdiplus;
    // Scale the 24×24 design grid into the target square.
    const REAL k = static_cast<REAL>(size) / 24.0f;
    Matrix m;
    m.Translate(static_cast<REAL>(left), static_cast<REAL>(top));
    m.Scale(k, k);
    path.SetFillMode(FillModeWinding);
    path.Transform(&m);
    Pen pen(Color(255, GetRValue(color), GetGValue(color), GetBValue(color)),
            static_cast<REAL>(penWidth) * k);
    pen.SetAlignment(PenAlignmentInset);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.DrawPath(&pen, &path);
}

} // namespace

bool iconsGdiplusAvailable() {
    if (!g_gdiplusTried) {
        g_gdiplusTried = true;
        Gdiplus::GdiplusStartupInput input;
        input.GdiplusVersion = 1;
        input.SuppressBackgroundThread = false;
        Gdiplus::Status st = Gdiplus::GdiplusStartup(
            &g_gdiplusToken, &input, nullptr);
        g_gdiplusOk = (st == Gdiplus::Ok) && (g_gdiplusToken != 0);
        if (!g_gdiplusOk) {
            utils::Log::warn("GDI+ startup failed - falling back to glyph buttons");
        }
    }
    return g_gdiplusOk;
}

void drawIcon(HDC hdc, IconId id, int left, int top, int size, COLORREF color) {
    if (!iconsGdiplusAvailable() || size <= 0) {
        return;
    }
    Gdiplus::Graphics g(hdc);
    Gdiplus::GraphicsPath path;
    buildIconPath(path, id);
    // 1.8 on the 24-grid (material outline weight).
    strokePath(g, path, left, top, size, color, 1.8f);
}

HICON createToolbarIcon(IconId id, int size, COLORREF strokeColor,
                        COLORREF backgroundColor) {
    if (size <= 0 || !iconsGdiplusAvailable()) {
        return nullptr;
    }
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bmp = CreateDIBSection(screen, reinterpret_cast<const BITMAPINFO*>(&bi),
                                   DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp == nullptr || bits == nullptr) {
        if (bmp != nullptr) {
            DeleteObject(bmp);
        }
        ReleaseDC(nullptr, screen);
        return nullptr;
    }
    // Fill the background (toolbar icons are opaque squares).
    {
        Gdiplus::Bitmap wrapper(bmp, nullptr);
        Gdiplus::Graphics bg(&wrapper);
        Gdiplus::SolidBrush back(Gdiplus::Color(
            255, GetRValue(backgroundColor), GetGValue(backgroundColor),
            GetBValue(backgroundColor)));
        bg.FillRectangle(&back, 0, 0, size, size);
        Gdiplus::GraphicsPath path;
        buildIconPath(path, id);
        strokePath(bg, path, 0, 0, size, strokeColor, 1.8f);
        // MDN: GDI+ caches drawing output; flush before the DIB bits are
        // read by CreateIconIndirect (GetHDC/ReleaseHDC forces a flush).
        const HDC flush = bg.GetHDC();
        bg.ReleaseHDC(flush);
    }
    ReleaseDC(nullptr, screen);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = bmp;
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(bmp);
    DeleteObject(mask);
    return icon;
}

} // namespace mn::render
