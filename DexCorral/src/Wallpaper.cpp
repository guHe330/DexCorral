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
 * Wallpaper.cpp - The desktop wallpaper as it shows on a monitor
 */

#include "Wallpaper.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <algorithm>
#include <string>

namespace Wallpaper
{
namespace
{
template <typename T> struct ComPtr
{
    T *p = nullptr;
    ~ComPtr()
    {
        if (p)
            p->Release();
    }
    T **operator&() { return &p; }
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

bool FileExists(const std::wstring &path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return !path.empty() && attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

/// The copy Windows keeps of the picture it shows, also during a slide show
std::wstring TranscodedWallpaper()
{
    PWSTR roaming = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        path = std::wstring(roaming) + L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper";
    CoTaskMemFree(roaming);
    return path;
}

LONG Overlap(const RECT &a, const RECT &b)
{
    RECT both;
    return IntersectRect(&both, &a, &b) ? (both.right - both.left) * (both.bottom - both.top) : 0;
}

/// Decodes `path`, scaled down so neither side exceeds `maxSide`
bool Decode(const std::wstring &path, int maxSide, Picture &picture)
{
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
        return false;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)))
        return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
        return false;

    IWICBitmapSource *source = frame.p;
    ComPtr<IWICBitmapScaler> scaler;
    UINT outW = w, outH = h;
    if ((int)std::max(w, h) > maxSide)
    {
        const double scale = (double)maxSide / std::max(w, h);
        outW = std::max(1u, (UINT)(w * scale));
        outH = std::max(1u, (UINT)(h * scale));
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(frame.p, outW, outH, WICBitmapInterpolationModeFant)))
            return false;
        source = scaler.p;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)))
        return false;
    std::vector<uint32_t> pixels((size_t)outW * outH);
    if (FAILED(converter->CopyPixels(nullptr, outW * 4, (UINT)(pixels.size() * 4), (BYTE *)pixels.data())))
        return false;
    for (auto &px : pixels)
        px &= 0xFFFFFF; // BGRA in memory is 0xAARRGGBB: keep the colour
    picture.pixels = std::move(pixels);
    picture.width = (int)outW;
    picture.height = (int)outH;
    picture.naturalWidth = (int)w;
    picture.naturalHeight = (int)h;
    return true;
}
} // namespace

Picture Load(const RECT &onScreen, int maxSide)
{
    Picture picture;
    HMONITOR monitor = MonitorFromRect(&onScreen, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);
    picture.area = mi.rcMonitor;
    picture.background = WallpaperMath::Rgb(GetRValue(GetSysColor(COLOR_DESKTOP)), GetGValue(GetSysColor(COLOR_DESKTOP)),
                                            GetBValue(GetSysColor(COLOR_DESKTOP)));

    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring path;
    {
        ComPtr<IDesktopWallpaper> wallpaper;
        if (SUCCEEDED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&wallpaper))))
        {
            DESKTOP_WALLPAPER_POSITION position = DWPOS_FILL;
            if (SUCCEEDED(wallpaper->GetPosition(&position)))
                picture.fit = WallpaperMath::FitFromPosition((int)position);
            COLORREF background = 0;
            if (SUCCEEDED(wallpaper->GetBackgroundColor(&background)))
                picture.background =
                    WallpaperMath::Rgb(GetRValue(background), GetGValue(background), GetBValue(background));

            // The monitor that shows most of the Corral, by its device path
            UINT count = 0;
            LPWSTR best = nullptr;
            LONG bestOverlap = -1;
            if (SUCCEEDED(wallpaper->GetMonitorDevicePathCount(&count)))
            {
                for (UINT i = 0; i < count; i++)
                {
                    LPWSTR id = nullptr;
                    RECT r = {};
                    if (FAILED(wallpaper->GetMonitorDevicePathAt(i, &id)) || FAILED(wallpaper->GetMonitorRECT(id, &r)))
                    {
                        CoTaskMemFree(id);
                        continue;
                    }
                    const LONG overlap = Overlap(r, onScreen);
                    if (overlap > bestOverlap)
                    {
                        CoTaskMemFree(best);
                        best = id;
                        bestOverlap = overlap;
                        picture.area = r;
                    }
                    else
                        CoTaskMemFree(id);
                }
            }
            LPWSTR file = nullptr;
            if (SUCCEEDED(wallpaper->GetWallpaper(picture.fit == WallpaperMath::Fit::Span ? nullptr : best, &file)) &&
                file)
                path = file;
            CoTaskMemFree(file);
            CoTaskMemFree(best);
        }
    }
    if (picture.fit == WallpaperMath::Fit::Span)
        picture.area = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                        GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                        GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN)};

    // A slide show or Windows Spotlight may name no file: the transcoded copy is
    // the picture shown. Only while Windows shows a picture at all: with a plain
    // colour the copy of an earlier picture stays behind.
    if (!FileExists(path) || !Decode(path, maxSide, picture))
    {
        wchar_t shown[MAX_PATH] = {};
        SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, shown, 0);
        const std::wstring transcoded = TranscodedWallpaper();
        if (shown[0] && !(FileExists(shown) && Decode(shown, maxSide, picture)) && FileExists(transcoded))
            Decode(transcoded, maxSide, picture);
    }
    if (SUCCEEDED(init))
        CoUninitialize();
    return picture;
}

uint32_t ColorAt(const Picture &picture, double screenX, double screenY, int radius)
{
    if (!picture.HasImage())
        return picture.background;
    const int areaW = picture.area.right - picture.area.left, areaH = picture.area.bottom - picture.area.top;
    const WallpaperMath::Placement placement =
        WallpaperMath::Place(picture.fit, picture.naturalWidth, picture.naturalHeight, areaW, areaH);
    int u = 0, v = 0;
    if (!WallpaperMath::SourceAt(placement, picture.naturalWidth, picture.naturalHeight,
                                 screenX - picture.area.left, screenY - picture.area.top, u, v))
        return picture.background;
    // From the picture's own size to the decoded one
    const int x = std::min(picture.width - 1, (int)((long long)u * picture.width / picture.naturalWidth));
    const int y = std::min(picture.height - 1, (int)((long long)v * picture.height / picture.naturalHeight));
    if (radius <= 0)
        return picture.pixels[(size_t)y * picture.width + x];
    std::vector<uint32_t> around;
    for (int dy = -radius; dy <= radius; dy++)
        for (int dx = -radius; dx <= radius; dx++)
        {
            const int px = x + dx, py = y + dy;
            if (px >= 0 && py >= 0 && px < picture.width && py < picture.height)
                around.push_back(picture.pixels[(size_t)py * picture.width + px]);
        }
    return WallpaperMath::Average(around, picture.background);
}

std::vector<uint32_t> ColorsIn(const Picture &picture, const RECT &onScreen, int step)
{
    std::vector<uint32_t> colors;
    step = std::max(1, step);
    for (LONG y = onScreen.top; y < onScreen.bottom; y += step)
        for (LONG x = onScreen.left; x < onScreen.right; x += step)
            colors.push_back(ColorAt(picture, x, y));
    return colors;
}
} // namespace Wallpaper
