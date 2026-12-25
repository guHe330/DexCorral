/**
 * DexCorral - a free and open source Windows desktop icon organizer
 * Copyright (C) 2026 Gunter Heiss
 *
 * For more information see: https://dexcorral.com
 * The DexCorral project is hosted on GitHub: https://github.com/guHe330/DexCorral
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * AppearanceTools.cpp - Preset tiles and the wallpaper eyedropper
 */

#include "AppearanceTools.h"
#include "AccentColor.h"
#include "App.h"
#include "ChromeAlpha.h"
#include "Constants.h"
#include "DialogSkin.h"
#include "DialogTemplate.h"
#include "Strings.h"
#include "WallpaperMath.h"
#include <CommCtrl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <uxtheme.h>

using WallpaperMath::Blue;
using WallpaperMath::Green;
using WallpaperMath::Red;
using WallpaperMath::Rgb;

namespace AppearanceTools
{
namespace
{
/// `over` laid on `under` at `alpha` (0 to 255)
uint32_t Mix(uint32_t under, uint32_t over, int alpha)
{
    alpha = std::clamp(alpha, 0, 255);
    auto m = [alpha](int u, int o) { return (u * (255 - alpha) + o * alpha + 127) / 255; };
    return Rgb(m(Red(under), Red(over)), m(Green(under), Green(over)), m(Blue(under), Blue(over)));
}

/// "#AARRGGBB" or "#RRGGBB" as 0xAARRGGBB (alpha 0 for the short form)
unsigned ParseHex(const std::string &hex, unsigned fallback)
{
    unsigned value = fallback;
    if (hex.size() >= 7 && hex[0] == '#')
        sscanf_s(hex.c_str() + 1, "%x", &value);
    return value;
}

COLORREF ToColorRef(uint32_t rgb) { return RGB(Red(rgb), Green(rgb), Blue(rgb)); }
uint32_t FromColorRef(COLORREF c) { return Rgb(GetRValue(c), GetGValue(c), GetBValue(c)); }

std::wstring HexOf(uint32_t rgb)
{
    wchar_t text[8];
    swprintf_s(text, L"#%06X", rgb & 0xFFFFFF);
    return text;
}
} // namespace

HBITMAP RenderLookTile(const AppearanceSettings &look, int w, int h, const Wallpaper::Picture *wallpaper,
                       const RECT &corralOnScreen, const wchar_t *title)
{
    if (w <= 8 || h <= 8)
        return nullptr;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // Top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits)
        return bitmap;
    uint32_t *px = (uint32_t *)bits;

    // Backdrop: what lies behind the Corral and a margin around it
    const double cw = std::max<LONG>(1, corralOnScreen.right - corralOnScreen.left);
    const double ch = std::max<LONG>(1, corralOnScreen.bottom - corralOnScreen.top);
    const double margin = 0.2; // Of the Corral's size, on each side
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            uint32_t c;
            if (wallpaper)
                c = Wallpaper::ColorAt(*wallpaper, corralOnScreen.left - cw * margin + (x + 0.5) * cw * (1 + 2 * margin) / w,
                                       corralOnScreen.top - ch * margin + (y + 0.5) * ch * (1 + 2 * margin) / h);
            else
            {
                const COLORREF desktop = GetSysColor(COLOR_DESKTOP); // The plain colour Windows shows
                c = Rgb(GetRValue(desktop), GetGValue(desktop), GetBValue(desktop));
            }
            px[y * w + x] = c;
        }

    // The Corral where it sits in front of that backdrop
    const int L = (int)std::lround(w * margin / (1 + 2 * margin)), R = w - L;
    const int T = (int)std::lround(h * margin / (1 + 2 * margin)), B = h - T;
    const std::string colorHex =
        look.UseAccentColor ? AccentColor::Background(look.ColorHex, App::AccentRgb()) : look.ColorHex;
    const unsigned argb = ParseHex(colorHex, 0x99000000);
    const uint32_t tab = argb & 0xFFFFFF;
    const int bodyAlpha = (int)(argb >> 24);
    const int headerAlpha = ChromeAlpha::ClampHeaderOpacity(look.HeaderOpacity);
    const int headerH = std::clamp((B - T) * look.TitleBarHeight / 100, 4, (B - T) / 2);
    for (int y = T; y < B; y++)
        for (int x = L; x < R; x++)
            px[y * w + x] = Mix(px[y * w + x], tab, y < T + headerH ? headerAlpha : bodyAlpha);

    // Three icons with their labels, spaced as the look spaces them
    const int bodyTop = T + headerH, bodyH = B - bodyTop;
    const int s = std::max(4, bodyH * 2 / 5);
    const int gap = std::max(2, s * 55 * look.IconSpacingXPercent / 10000);
    const int labelH = std::max(1, s / 7);
    const int iconTop = bodyTop + std::max(1, (bodyH - s - 2 * labelH) / 2);
    const uint32_t tint = ParseHex(look.IconTintColor, 0) & 0xFFFFFF;
    const uint32_t icons[] = {Rgb(0xF2, 0xC1, 0x4E), Rgb(0x5B, 0x9B, 0xD5), Rgb(0xE6, 0xE6, 0xE6)};
    const int labelAlpha = ChromeAlpha::ClampTextOpacity(look.IconLabelOpacity);
    int x0 = L + std::max(2, gap * 2 / 3);
    for (uint32_t icon : icons)
    {
        if (x0 + s > R - 2)
            break;
        const uint32_t tinted = Mix(icon, tint, look.IconTintStrength * 2 / 3);
        const double round = std::max(1.0, s / 5.0); // Rounded corners, as icons have them
        for (int y = iconTop; y < iconTop + s && y < B - 1; y++)
            for (int x = x0; x < x0 + s; x++)
            {
                const double dx = std::max({0.0, x0 + round - (x + 0.5), (x + 0.5) - (x0 + s - round)});
                const double dy = std::max({0.0, iconTop + round - (y + 0.5), (y + 0.5) - (iconTop + s - round)});
                const double coverage = std::clamp(round + 0.5 - std::sqrt(dx * dx + dy * dy), 0.0, 1.0);
                if (coverage > 0)
                    px[y * w + x] = Mix(px[y * w + x], tinted, (int)(look.IconOpacity * coverage));
            }
        const int labelTop = iconTop + s + std::max(1, s / 6);
        for (int y = labelTop; y < labelTop + labelH && y < B - 1; y++)
            for (int x = x0 + s / 10; x < x0 + s - s / 10; x++)
                px[y * w + x] = Mix(px[y * w + x], Rgb(255, 255, 255), labelAlpha);
        x0 += s + gap;
    }

    // The 1px border, as the Corral draws it
    const uint32_t border = Rgb(CORRAL_BORDER_R, CORRAL_BORDER_G, CORRAL_BORDER_B);
    const int borderAlpha = ChromeAlpha::ClampBorderOpacity(look.BorderOpacity);
    for (int x = L; x < R; x++)
    {
        px[T * w + x] = Mix(px[T * w + x], border, borderAlpha);
        px[(B - 1) * w + x] = Mix(px[(B - 1) * w + x], border, borderAlpha);
    }
    for (int y = T + 1; y < B - 1; y++)
    {
        px[y * w + L] = Mix(px[y * w + L], border, borderAlpha);
        px[y * w + R - 1] = Mix(px[y * w + R - 1], border, borderAlpha);
    }

    // A sample label in the header font and colour
    const uint32_t headerAt = px[(T + headerH / 2) * w + L + 2];
    const uint32_t fontColor = look.UseAccentColor ? ParseHex(AccentColor::TextOn(App::AccentRgb()), 0xFFFFFF) & 0xFFFFFF
                                                   : ParseHex(look.HeaderFontColor, 0xFFFFFF) & 0xFFFFFF;
    if (HDC dc = CreateCompatibleDC(nullptr))
    {
        HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
        wchar_t faceName[LF_FACESIZE] = {};
        MultiByteToWideChar(CP_UTF8, 0, look.HeaderFontName.empty() ? "Segoe UI" : look.HeaderFontName.c_str(), -1,
                            faceName, LF_FACESIZE - 1);
        HFONT font = CreateFontW(-std::max(6, headerH * 2 / 3), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, faceName);
        HGDIOBJ oldFont = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, ToColorRef(Mix(headerAt, fontColor, ChromeAlpha::ClampTextOpacity(look.HeaderFontOpacity))));
        RECT text = {L + std::max(2, headerH / 3), T, R - 2, T + headerH};
        DrawTextW(dc, title && *title ? title : L"Aa", -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        DeleteObject(font);
        SelectObject(dc, oldBitmap);
        DeleteDC(dc);
    }
    GdiFlush();
    for (int i = 0; i < w * h; i++)
        px[i] |= 0xFF000000; // GDI clears the alpha of what it draws: the whole tile is opaque
    return bitmap;
}

// ============================================================================
// The eyedropper
// ============================================================================

namespace
{
constexpr WORD IDC_PICK_VIEW = 201;
constexpr WORD IDC_PICK_SWATCH = 202;
constexpr WORD IDC_PICK_HEX = 203;
constexpr WORD IDC_PICK_HINT = 204;
constexpr WORD IDC_PICK_SUGGEST_LABEL = 205;
constexpr WORD IDC_PICK_SUGGEST = 210; // and the next ones, one per suggestion
constexpr int SUGGESTIONS = 8;

// Layout in dialog units
constexpr short PICK_W = 252;
constexpr short PICK_VIEW_X = 12, PICK_VIEW_Y = 10, PICK_VIEW_W = 228, PICK_VIEW_H = 128;
constexpr short PICK_FOOTER_TOP = 204;

struct PickData
{
    Wallpaper::Picture picture;
    RECT corral = {};
    COLORREF original = 0;
    uint32_t picked = 0;  // 0xRRGGBB
    uint32_t shown = 0;   // In the swatch: the picked one, or the one under the mouse
    std::function<void(COLORREF)> preview;
    uint32_t suggestions[SUGGESTIONS] = {};
    int suggestionCount = 0;
    HBRUSH swatch = nullptr;
    // The view: a picture of the area the wallpaper is laid on, letterboxed into the control
    HBITMAP view = nullptr;
    SIZE viewSize = {};
    RECT image = {}; // Where the area shows in the view, client pixels
    POINT marker = {};
    bool hasMarker = false;
};

bool ViewToScreen(const PickData &d, int x, int y, double &sx, double &sy)
{
    const int iw = d.image.right - d.image.left, ih = d.image.bottom - d.image.top;
    if (iw <= 0 || ih <= 0)
        return false;
    const RECT &a = d.picture.area;
    sx = a.left + (x - d.image.left + 0.5) * (a.right - a.left) / iw;
    sy = a.top + (y - d.image.top + 0.5) * (a.bottom - a.top) / ih;
    return true;
}

POINT ScreenToView(const PickData &d, LONG sx, LONG sy)
{
    const RECT &a = d.picture.area;
    const double aw = std::max<LONG>(1, a.right - a.left), ah = std::max<LONG>(1, a.bottom - a.top);
    return {d.image.left + (LONG)std::lround((sx - a.left) * (d.image.right - d.image.left) / aw),
            d.image.top + (LONG)std::lround((sy - a.top) * (d.image.bottom - d.image.top) / ah)};
}

void BuildView(PickData &d, HWND view)
{
    if (d.view)
        DeleteObject(d.view);
    d.view = nullptr;
    RECT rc;
    GetClientRect(view, &rc);
    const int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0)
        return;
    const RECT &a = d.picture.area;
    const double aw = std::max<LONG>(1, a.right - a.left), ah = std::max<LONG>(1, a.bottom - a.top);
    const double scale = std::min(w / aw, h / ah);
    const int iw = std::max(1, (int)(aw * scale)), ih = std::max(1, (int)(ah * scale));
    d.image = {(w - iw) / 2, (h - ih) / 2, (w - iw) / 2 + iw, (h - ih) / 2 + ih};

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    d.view = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!d.view || !bits)
        return;
    uint32_t *px = (uint32_t *)bits;
    const uint32_t behind = FromColorRef(DialogSkin::CurrentPalette().body);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            double sx, sy;
            const bool inside = x >= d.image.left && x < d.image.right && y >= d.image.top && y < d.image.bottom;
            px[y * w + x] = inside && ViewToScreen(d, x, y, sx, sy) ? Wallpaper::ColorAt(d.picture, sx, sy) : behind;
        }
    d.viewSize = {w, h};
}

void ShowColor(HWND hDlg, PickData &d, uint32_t rgb)
{
    d.shown = rgb;
    if (d.swatch)
        DeleteObject(d.swatch);
    d.swatch = CreateSolidBrush(ToColorRef(rgb));
    InvalidateRect(GetDlgItem(hDlg, IDC_PICK_SWATCH), nullptr, TRUE);
    SetDlgItemTextW(hDlg, IDC_PICK_HEX, HexOf(rgb).c_str());
}

void Pick(HWND hDlg, PickData &d, uint32_t rgb)
{
    d.picked = rgb;
    ShowColor(hDlg, d, rgb);
    if (d.preview)
        d.preview(ToColorRef(rgb));
}

/// The colour at a point of the view: a few of the picture's pixels around it, so one odd pixel does not decide
bool ColorInView(const PickData &d, int x, int y, uint32_t &rgb)
{
    double sx, sy;
    if (x < d.image.left || x >= d.image.right || y < d.image.top || y >= d.image.bottom || !ViewToScreen(d, x, y, sx, sy))
        return false;
    rgb = Wallpaper::ColorAt(d.picture, sx, sy, 1);
    return true;
}

void PickInView(HWND view, PickData &d, int x, int y)
{
    x = std::clamp(x, (int)d.image.left, (int)d.image.right - 1);
    y = std::clamp(y, (int)d.image.top, (int)d.image.bottom - 1);
    uint32_t rgb;
    if (!ColorInView(d, x, y, rgb))
        return;
    d.marker = {x, y};
    d.hasMarker = true;
    Pick(GetParent(view), d, rgb);
    InvalidateRect(view, nullptr, FALSE);
}

void PaintView(HWND view, PickData &d)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(view, &ps);
    RECT rc;
    GetClientRect(view, &rc);
    if (!d.view || d.viewSize.cx != rc.right || d.viewSize.cy != rc.bottom)
        BuildView(d, view);
    if (HDC mem = CreateCompatibleDC(dc))
    {
        HGDIOBJ old = SelectObject(mem, d.view);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteDC(mem);
    }
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));

    // Where the Corral is: an outline in the accent colour, so the spot behind it is easy to find
    const POINT tl = ScreenToView(d, d.corral.left, d.corral.top), br = ScreenToView(d, d.corral.right, d.corral.bottom);
    const unsigned accent = App::AccentRgb();
    HPEN outline = CreatePen(PS_SOLID, 2, RGB((accent >> 16) & 0xFF, (accent >> 8) & 0xFF, accent & 0xFF));
    HGDIOBJ oldPen = SelectObject(dc, outline);
    Rectangle(dc, tl.x, tl.y, br.x, br.y);

    // The point picked: a white ring inside a dark one, seen on any colour
    if (d.hasMarker)
    {
        const int r = MulDiv(5, GetDpiForWindow(view), 96);
        HPEN dark = CreatePen(PS_SOLID, 3, RGB(0, 0, 0));
        HPEN light = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        SelectObject(dc, dark);
        Ellipse(dc, d.marker.x - r, d.marker.y - r, d.marker.x + r + 1, d.marker.y + r + 1);
        SelectObject(dc, light);
        Ellipse(dc, d.marker.x - r, d.marker.y - r, d.marker.x + r + 1, d.marker.y + r + 1);
        SelectObject(dc, oldPen);
        DeleteObject(dark);
        DeleteObject(light);
    }
    SelectObject(dc, oldPen);
    DeleteObject(outline);
    SelectObject(dc, oldBrush);
    if (GetFocus() == view)
        DrawFocusRect(dc, &rc);
    EndPaint(view, &ps);
}

LRESULT CALLBACK ViewProc(HWND view, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref)
{
    PickData &d = *(PickData *)ref;
    switch (msg)
    {
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintView(view, d);
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_CROSS));
        return TRUE;
    case WM_LBUTTONDOWN:
        SetFocus(view);
        SetCapture(view);
        PickInView(view, d, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == view)
            ReleaseCapture();
        return 0;
    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, view, 0};
        TrackMouseEvent(&tme);
        if ((wParam & MK_LBUTTON) && GetCapture() == view)
            PickInView(view, d, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        else
        {
            // Under the mouse, before it is clicked
            uint32_t rgb;
            ShowColor(GetParent(view), d,
                      ColorInView(d, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), rgb) ? rgb : d.picked);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        ShowColor(GetParent(view), d, d.picked);
        return 0;
    case WM_KEYDOWN:
    {
        int dx = 0, dy = 0;
        const int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
        switch (wParam)
        {
        case VK_LEFT: dx = -step; break;
        case VK_RIGHT: dx = step; break;
        case VK_UP: dy = -step; break;
        case VK_DOWN: dy = step; break;
        default: return DefSubclassProc(view, msg, wParam, lParam);
        }
        if (!d.hasMarker)
        {
            // From the middle of the Corral: the colour right behind it
            const POINT tl = ScreenToView(d, d.corral.left, d.corral.top);
            const POINT br = ScreenToView(d, d.corral.right, d.corral.bottom);
            d.marker = {(tl.x + br.x) / 2, (tl.y + br.y) / 2};
            dx = dy = 0;
        }
        PickInView(view, d, d.marker.x + dx, d.marker.y + dy);
        return 0;
    }
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(view, nullptr, FALSE);
        break;
    case WM_SIZE:
        BuildView(d, view);
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(view, ViewProc, 1);
        break;
    }
    return DefSubclassProc(view, msg, wParam, lParam);
}

void FillSuggestions(PickData &d)
{
    // First the colour right behind the Corral, then the picture's main colours
    const RECT &a = d.picture.area;
    const int step = std::max(1, (int)std::max(a.right - a.left, a.bottom - a.top) / 160);
    const int corralStep = std::max(1, (int)std::max(d.corral.right - d.corral.left, d.corral.bottom - d.corral.top) / 40);
    d.suggestions[0] = WallpaperMath::Average(Wallpaper::ColorsIn(d.picture, d.corral, corralStep), d.picture.background);
    d.suggestionCount = 1;
    for (uint32_t c : WallpaperMath::Palette(Wallpaper::ColorsIn(d.picture, a, step), SUGGESTIONS))
    {
        if (d.suggestionCount == SUGGESTIONS)
            break;
        if (WallpaperMath::Distance(c, d.suggestions[0]) >= 40)
            d.suggestions[d.suggestionCount++] = c;
    }
}

INT_PTR CALLBACK PickDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PickData *d = (PickData *)GetWindowLongPtrW(hDlg, GWLP_USERDATA);
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        d = (PickData *)lParam;
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)d);
        DialogSkin::Attach(hDlg, PICK_FOOTER_TOP);
        DialogSkin::BringToFrontWhenShown(hDlg);
        DialogSkin::MakeHint(hDlg, IDC_PICK_HINT);
        SetWindowSubclass(GetDlgItem(hDlg, IDC_PICK_VIEW), ViewProc, 1, (DWORD_PTR)d);
        SetDlgItemTextW(hDlg, IDC_PICK_HINT, Tr(d->picture.HasImage() ? Str::Lbl_WallpaperHint : Str::Lbl_WallpaperPlain));
        FillSuggestions(*d);
        for (int i = 0; i < SUGGESTIONS; i++)
        {
            HWND button = GetDlgItem(hDlg, IDC_PICK_SUGGEST + i);
            if (i >= d->suggestionCount)
            {
                ShowWindow(button, SW_HIDE);
                continue;
            }
            // The name a screen reader reads; the button itself shows only the colour
            SetWindowTextW(button, i == 0 ? TrFmt(Str::Swatch_BehindCorral, HexOf(d->suggestions[0])).c_str()
                                          : HexOf(d->suggestions[i]).c_str());
        }
        ShowColor(hDlg, *d, d->picked);

        // Over the window it came from
        if (HWND owner = GetWindow(hDlg, GW_OWNER))
        {
            RECT o, r;
            GetWindowRect(owner, &o);
            GetWindowRect(hDlg, &r);
            MONITORINFO mi = {sizeof(mi)};
            GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
            const int w = r.right - r.left, h = r.bottom - r.top;
            const int x = std::clamp((int)(o.left + o.right - w) / 2, (int)mi.rcWork.left, (int)mi.rcWork.right - w);
            const int y = std::clamp((int)(o.top + o.bottom - h) / 2, (int)mi.rcWork.top, (int)mi.rcWork.bottom - h);
            SetWindowPos(hDlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        if (d && GetDlgCtrlID((HWND)lParam) == IDC_PICK_SWATCH && d->swatch)
            return (INT_PTR)d->swatch;
        break;
    case WM_DRAWITEM:
    {
        const auto *di = (const DRAWITEMSTRUCT *)lParam;
        if (d && di && di->CtlID >= IDC_PICK_SUGGEST && di->CtlID < IDC_PICK_SUGGEST + SUGGESTIONS)
        {
            const DialogSkin::Palette c = DialogSkin::CurrentPalette();
            const bool focus = (di->itemState & ODS_FOCUS) != 0;
            RECT r = di->rcItem;
            HBRUSH back = CreateSolidBrush(c.body);
            FillRect(di->hDC, &r, back);
            DeleteObject(back);
            InflateRect(&r, -1, -1);
            const int radius = MulDiv(3, GetDpiForWindow(di->hwndItem), 96);
            DialogSkin::FillRoundRect(di->hDC, r, radius, ToColorRef(d->suggestions[di->CtlID - IDC_PICK_SUGGEST]),
                                      focus ? c.accent : c.line, c.body);
            if (focus && !(di->itemState & ODS_NOFOCUSRECT))
            {
                RECT f = di->rcItem;
                DrawFocusRect(di->hDC, &f);
            }
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
    {
        const int id = LOWORD(wParam);
        if (d && id >= IDC_PICK_SUGGEST && id < IDC_PICK_SUGGEST + d->suggestionCount)
        {
            d->hasMarker = false;
            InvalidateRect(GetDlgItem(hDlg, IDC_PICK_VIEW), nullptr, FALSE);
            Pick(hDlg, *d, d->suggestions[id - IDC_PICK_SUGGEST]);
            return TRUE;
        }
        if (id == IDOK || id == IDCANCEL)
        {
            EndDialog(hDlg, id);
            return TRUE;
        }
        break;
    }
    case WM_DESTROY:
        if (d)
        {
            if (d->swatch)
                DeleteObject(d->swatch);
            if (d->view)
                DeleteObject(d->view);
            d->swatch = nullptr;
            d->view = nullptr;
        }
        break;
    }
    INT_PTR skinned;
    if (DialogSkin::HandleMessage(hDlg, msg, wParam, lParam, skinned))
        return skinned;
    return FALSE;
}
} // namespace

bool PickWallpaperColor(HWND owner, const RECT &corralOnScreen, COLORREF &color,
                        const std::function<void(COLORREF)> &preview)
{
    PickData d;
    d.picture = Wallpaper::Load(corralOnScreen);
    d.corral = corralOnScreen;
    d.original = color;
    d.picked = d.shown = FromColorRef(color);
    d.preview = preview;

    WORD buffer[2 * DIALOG_TEMPLATE_BUFFER_SIZE / sizeof(WORD)] = {};
    WORD *p = BeginDlgTemplate(buffer, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_SETFONT, 0,
                               PICK_W, PICK_FOOTER_TOP + 28, Tr(Str::Title_WallpaperColor));
    WORD count = 0;
    auto add = [&](DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const wchar_t *text)
    {
        p = AddDlgItem(p, style, x, y, cx, cy, id, 0xFFFF, cls, text);
        count++;
    };
    const DWORD label = WS_CHILD | WS_VISIBLE | SS_LEFT;
    // The picture; its text is the name a screen reader gives it, the control draws no text
    add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | SS_NOTIFY, PICK_VIEW_X, PICK_VIEW_Y, PICK_VIEW_W, PICK_VIEW_H, IDC_PICK_VIEW,
        DLG_CLASS_STATIC, Tr(Str::Title_WallpaperColor));
    const short rowY = PICK_VIEW_Y + PICK_VIEW_H + 6;
    add(WS_CHILD | WS_VISIBLE | WS_BORDER, PICK_VIEW_X, rowY, 28, 14, IDC_PICK_SWATCH, DLG_CLASS_STATIC, nullptr);
    add(label | SS_NOPREFIX, PICK_VIEW_X + 34, rowY + 3, 44, 10, IDC_PICK_HEX, DLG_CLASS_STATIC, L"");
    add(label | SS_NOPREFIX, PICK_VIEW_X + 82, rowY, PICK_VIEW_W - 82, 18, IDC_PICK_HINT, DLG_CLASS_STATIC, L"");
    const short suggestY = rowY + 24;
    add(label | WS_GROUP, PICK_VIEW_X, suggestY + 3, 60, 10, IDC_PICK_SUGGEST_LABEL, DLG_CLASS_STATIC,
        Tr(Str::Lbl_Suggestions));
    for (int i = 0; i < SUGGESTIONS; i++)
        add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | (i == 0 ? WS_GROUP : 0), (short)(PICK_VIEW_X + 62 + i * 21),
            suggestY, 18, 14, (WORD)(IDC_PICK_SUGGEST + i), DLG_CLASS_BUTTON, L"");
    const short buttonY = PICK_FOOTER_TOP + 7;
    add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | WS_GROUP, PICK_W - 12 - 54 - 6 - 54, buttonY, 54, 14,
        IDOK, DLG_CLASS_BUTTON, Tr(Str::Btn_OK));
    add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, PICK_W - 12 - 54, buttonY, 54, 14, IDCANCEL,
        DLG_CLASS_BUTTON, Tr(Str::Btn_Cancel));
    ((DLGTEMPLATE *)buffer)->cdit = count;

    const INT_PTR result =
        DialogBoxIndirectParamW(GetModuleHandleW(nullptr), (DLGTEMPLATE *)buffer, owner, PickDlgProc, (LPARAM)&d);
    if (result == IDOK)
    {
        color = ToColorRef(d.picked);
        return true;
    }
    if (preview)
        preview(d.original); // Back to the colour from before
    return false;
}

// ============================================================================
// The preset gallery
// ============================================================================

namespace
{
constexpr WORD IDC_GALLERY_FRAME = 301; // Where the list goes; a list view is no predefined class
constexpr WORD IDC_GALLERY_LIST = 302;
constexpr WORD IDC_GALLERY_HINT = 303;
constexpr short GALLERY_W = 440;
constexpr short GALLERY_LIST_H = 262;
constexpr short GALLERY_FOOTER_TOP = 10 + GALLERY_LIST_H + 20;
constexpr int GALLERY_COLUMNS = 3;

struct GalleryData
{
    const std::vector<GalleryEntry> *entries = nullptr;
    int selected = -1;
    RECT corral = {};
    std::wstring title;
    std::function<void(int)> preview;
    Wallpaper::Picture wallpaper;
    HIMAGELIST images = nullptr;
    bool filling = false;
};

void FillGallery(HWND list, GalleryData &d, SIZE tile)
{
    d.filling = true;
    ImageList_SetImageCount(d.images, (UINT)d.entries->size());
    const Wallpaper::Picture *wallpaper = &d.wallpaper;
    for (int i = 0; i < (int)d.entries->size(); i++)
    {
        const GalleryEntry &entry = (*d.entries)[i];
        if (HBITMAP picture =
                RenderLookTile(entry.look, tile.cx, tile.cy, wallpaper, d.corral, d.title.c_str()))
        {
            ImageList_Replace(d.images, i, picture, nullptr);
            DeleteObject(picture);
        }
        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.iItem = i;
        item.iImage = i;
        item.pszText = const_cast<wchar_t *>(entry.name.c_str());
        ListView_InsertItem(list, &item);
    }
    if (d.selected >= 0 && d.selected < (int)d.entries->size())
    {
        ListView_SetItemState(list, d.selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, d.selected, FALSE);
    }
    d.filling = false;
}

INT_PTR CALLBACK GalleryDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    GalleryData *d = (GalleryData *)GetWindowLongPtrW(hDlg, GWLP_USERDATA);
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        d = (GalleryData *)lParam;
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)d);
        DialogSkin::Attach(hDlg, GALLERY_FOOTER_TOP);
        DialogSkin::BringToFrontWhenShown(hDlg);
        DialogSkin::MakeHint(hDlg, IDC_GALLERY_HINT);

        // The list takes the frame's place
        HWND frame = GetDlgItem(hDlg, IDC_GALLERY_FRAME);
        RECT r;
        GetWindowRect(frame, &r);
        MapWindowPoints(nullptr, hDlg, (POINT *)&r, 2);
        DestroyWindow(frame);
        HWND list = CreateWindowExW(0, WC_LISTVIEWW, Tr(Str::Title_PresetGallery),
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_ICON | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                                        LVS_AUTOARRANGE,
                                    r.left, r.top, r.right - r.left, r.bottom - r.top, hDlg,
                                    (HMENU)(INT_PTR)IDC_GALLERY_LIST, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(list, WM_SETFONT, SendMessageW(hDlg, WM_GETFONT, 0, 0), FALSE);
        SetWindowPos(list, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); // First in tab order

        // Three tiles across, as large as the list allows
        const int dpi = GetDpiForWindow(hDlg);
        const int gap = MulDiv(20, dpi, 96);
        const int usable = (r.right - r.left) - GetSystemMetricsForDpi(SM_CXVSCROLL, dpi) - MulDiv(8, dpi, 96);
        SIZE tile;
        tile.cx = std::max(64, usable / GALLERY_COLUMNS - gap);
        tile.cy = tile.cx * 5 / 8;
        d->images = ImageList_Create(tile.cx, tile.cy, ILC_COLOR32, (int)d->entries->size(), 4);
        ListView_SetImageList(list, d->images, LVSIL_NORMAL);
        ListView_SetExtendedListViewStyle(list, LVS_EX_DOUBLEBUFFER);
        ListView_SetIconSpacing(list, tile.cx + gap, tile.cy + MulDiv(44, dpi, 96));
        // The grid in the middle, with room above the first row: a work area, as an icon view has no padding
        RECT client;
        GetClientRect(list, &client);
        const int gridW = GALLERY_COLUMNS * (tile.cx + gap);
        const int left = std::max(0, (int)(client.right - gridW) / 2);
        RECT work = {left, MulDiv(12, dpi, 96), left + gridW, client.bottom};
        ListView_SetWorkAreas(list, 1, &work);
        const DialogSkin::Palette colors = DialogSkin::CurrentPalette();
        SetWindowTheme(list, DialogSkin::IsDark() ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        ListView_SetBkColor(list, colors.field);
        ListView_SetTextBkColor(list, CLR_NONE);
        ListView_SetTextColor(list, colors.text);
        FillGallery(list, *d, tile);
        SetDlgItemTextW(hDlg, IDC_GALLERY_HINT, Tr(Str::Lbl_GalleryHint));

        // Over the window it came from
        if (HWND owner = GetWindow(hDlg, GW_OWNER))
        {
            RECT o, me;
            GetWindowRect(owner, &o);
            GetWindowRect(hDlg, &me);
            MONITORINFO mi = {sizeof(mi)};
            GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
            const int w = me.right - me.left, h = me.bottom - me.top;
            const int x = std::clamp((int)(o.left + o.right - w) / 2, (int)mi.rcWork.left, (int)mi.rcWork.right - w);
            const int y = std::clamp((int)(o.top + o.bottom - h) / 2, (int)mi.rcWork.top, (int)mi.rcWork.bottom - h);
            SetWindowPos(hDlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        SetFocus(list);
        return FALSE; // The focus is set
    }
    case WM_NOTIFY:
    {
        const NMHDR *nm = (const NMHDR *)lParam;
        if (!d || !nm || nm->idFrom != IDC_GALLERY_LIST)
            break;
        if (nm->code == LVN_ITEMCHANGED)
        {
            const auto *change = (const NMLISTVIEW *)lParam;
            if (!d->filling && (change->uChanged & LVIF_STATE) && (change->uNewState & LVIS_SELECTED) &&
                !(change->uOldState & LVIS_SELECTED))
            {
                d->selected = change->iItem;
                if (d->preview)
                    d->preview(change->iItem); // Shown on the Corral at once
            }
        }
        else if (nm->code == NM_DBLCLK && ((const NMITEMACTIVATE *)lParam)->iItem >= 0)
            PostMessageW(hDlg, WM_COMMAND, IDOK, 0);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (d && d->images)
        {
            ListView_SetImageList(GetDlgItem(hDlg, IDC_GALLERY_LIST), nullptr, LVSIL_NORMAL);
            ImageList_Destroy(d->images);
            d->images = nullptr;
        }
        break;
    }
    INT_PTR skinned;
    if (DialogSkin::HandleMessage(hDlg, msg, wParam, lParam, skinned))
        return skinned;
    return FALSE;
}
} // namespace

int ShowPresetGallery(HWND owner, const std::vector<GalleryEntry> &entries, int selected, const RECT &corralOnScreen,
                      const std::wstring &title, const std::function<void(int)> &preview)
{
    if (entries.empty())
        return -1;
    INITCOMMONCONTROLSEX classes = {sizeof(classes), ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&classes);

    GalleryData d;
    d.entries = &entries;
    d.selected = selected;
    d.corral = corralOnScreen;
    d.title = title;
    d.preview = preview;
    d.wallpaper = Wallpaper::Load(corralOnScreen);

    WORD buffer[DIALOG_TEMPLATE_BUFFER_SIZE / sizeof(WORD)] = {};
    WORD *p = BeginDlgTemplate(buffer, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_SETFONT, 0,
                               GALLERY_W, GALLERY_FOOTER_TOP + 28, Tr(Str::Title_PresetGallery));
    WORD count = 0;
    auto add = [&](DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const wchar_t *text)
    {
        p = AddDlgItem(p, style, x, y, cx, cy, id, 0xFFFF, cls, text);
        count++;
    };
    add(WS_CHILD, 10, 10, GALLERY_W - 20, GALLERY_LIST_H, IDC_GALLERY_FRAME, DLG_CLASS_STATIC, nullptr);
    add(WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 10, 10 + GALLERY_LIST_H + 6, GALLERY_W - 20, 10, IDC_GALLERY_HINT,
        DLG_CLASS_STATIC, L"");
    const short buttonY = GALLERY_FOOTER_TOP + 7;
    add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | WS_GROUP, GALLERY_W - 12 - 54 - 6 - 54, buttonY, 54, 14,
        IDOK, DLG_CLASS_BUTTON, Tr(Str::Btn_OK));
    add(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, GALLERY_W - 12 - 54, buttonY, 54, 14, IDCANCEL,
        DLG_CLASS_BUTTON, Tr(Str::Btn_Cancel));
    ((DLGTEMPLATE *)buffer)->cdit = count;

    const INT_PTR result =
        DialogBoxIndirectParamW(GetModuleHandleW(nullptr), (DLGTEMPLATE *)buffer, owner, GalleryDlgProc, (LPARAM)&d);
    return result == IDOK ? d.selected : -1;
}

HCURSOR MakeStyleBrushCursor(uint32_t tipRgb)
{
    const int size = GetSystemMetrics(SM_CXCURSOR) > 0 ? GetSystemMetrics(SM_CXCURSOR) : 32;
    const double k = size / 32.0;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color || !bits)
    {
        if (color)
            DeleteObject(color);
        return nullptr;
    }
    // Drawn as rounded strokes on a 32 x 32 grid: handle, metal band, bristles,
    // each with a dark edge, smoothed by how far a pixel lies from the stroke
    struct Stroke
    {
        double x0, y0, x1, y1, r;
        uint32_t rgb;
    };
    const Stroke strokes[] = {
        {27, 4, 16, 15, 2.2, Rgb(0x8A, 0x5A, 0x32)}, // Wooden handle
        {16, 15, 12.5, 18.5, 2.9, Rgb(0xC8, 0xC8, 0xC8)}, // Metal band
        {12, 19, 5, 26, 3.4, tipRgb & 0xFFFFFF},         // Bristles in the look's colour
    };
    auto distance = [](double px, double py, const Stroke &s)
    {
        const double dx = s.x1 - s.x0, dy = s.y1 - s.y0;
        const double t = std::clamp(((px - s.x0) * dx + (py - s.y0) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        const double ex = px - (s.x0 + t * dx), ey = py - (s.y0 + t * dy);
        return std::sqrt(ex * ex + ey * ey);
    };
    uint32_t *px = (uint32_t *)bits;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            const double gx = (x + 0.5) / k, gy = (y + 0.5) / k;
            double a = 0, r = 0, g = 0, b = 0; // Straight alpha, laid stroke over stroke
            auto over = [&](uint32_t rgb, double coverage)
            {
                if (coverage <= 0)
                    return;
                const double outA = coverage + a * (1 - coverage);
                r = (Red(rgb) * coverage + r * a * (1 - coverage)) / outA;
                g = (Green(rgb) * coverage + g * a * (1 - coverage)) / outA;
                b = (Blue(rgb) * coverage + b * a * (1 - coverage)) / outA;
                a = outA;
            };
            for (const Stroke &s : strokes)
                over(Rgb(0x10, 0x10, 0x10), std::clamp(s.r + 1.0 + 0.5 - distance(gx, gy, s), 0.0, 1.0)); // Edge
            for (const Stroke &s : strokes)
                over(s.rgb, std::clamp(s.r + 0.5 - distance(gx, gy, s), 0.0, 1.0));
            px[y * size + x] = ((uint32_t)std::lround(a * 255) << 24) | Rgb((int)std::lround(r), (int)std::lround(g),
                                                                            (int)std::lround(b));
        }
    std::vector<BYTE> zeros((size_t)((size + 15) / 16 * 2) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, zeros.data());
    ICONINFO info = {};
    info.fIcon = FALSE;
    info.xHotspot = (DWORD)std::lround(3 * k);
    info.yHotspot = (DWORD)std::lround(28 * k);
    info.hbmMask = mask;
    info.hbmColor = color;
    HCURSOR cursor = (HCURSOR)CreateIconIndirect(&info);
    DeleteObject(mask);
    DeleteObject(color);
    return cursor;
}
} // namespace AppearanceTools
