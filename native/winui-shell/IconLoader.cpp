#include "pch.h"
#include "IconLoader.h"
#include <shlobj.h>
#include <winrt/Windows.Storage.Streams.h>
#include <shobjidl_core.h>
#include <vector>

namespace SoundDeck {
AppIdentity LoadAppIdentity(std::wstring const& id, int size)
{
    AppIdentity result;
    if (id.empty())
        return result;
    winrt::com_ptr<IShellItem> item;
    if (SUCCEEDED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY, id.c_str(), IID_PPV_ARGS(item.put())))) {
        PWSTR name{};
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name) {
            result.name = name;
            CoTaskMemFree(name);
        }
        if (auto factory = item.try_as<IShellItemImageFactory>()) {
            HBITMAP bitmap{};
            if (SUCCEEDED(factory->GetImage(SIZE{size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) && bitmap) {
                BITMAP header{};
                GetObjectW(bitmap, sizeof(header), &header);
                const int width = header.bmWidth, height = header.bmHeight;
                if (width > 0 && height > 0) {
                    BITMAPINFO info{};
                    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    info.bmiHeader.biWidth = width;
                    info.bmiHeader.biHeight = -height;
                    info.bmiHeader.biPlanes = 1;
                    info.bmiHeader.biBitCount = 32;
                    info.bmiHeader.biCompression = BI_RGB;
                    std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
                    HDC dc = GetDC(nullptr);
                    const int rows = GetDIBits(dc, bitmap, 0, height, pixels.data(), &info, DIB_RGB_COLORS);
                    ReleaseDC(nullptr, dc);
                    if (rows == height) {
                        winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap image(width, height);
                        memcpy(image.PixelBuffer().data(), pixels.data(), pixels.size());
                        image.Invalidate();
                        result.icon = image;
                    }
                }
                DeleteObject(bitmap);
            }
        }
    }
    if (result.name.empty()) {
        // Unregistered desktop apps report their executable name.
        result.name = id;
        if (result.name.size() > 4 && _wcsicmp(result.name.c_str() + result.name.size() - 4, L".exe") == 0)
            result.name.resize(result.name.size() - 4);
    }
    return result;
}

winrt::Microsoft::UI::Xaml::Media::ImageSource LoadExecutableIcon(std::wstring const& path, int size)
{
    if (path.empty() || size <= 0)
        return nullptr;
    HICON icon{};
    if (SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, MAKELONG(size, size)) != S_OK || !icon)
        return nullptr;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    const size_t byteCount = static_cast<size_t>(size) * size * 4;
    std::vector<uint8_t> pixels;
    HDC dc = CreateCompatibleDC(nullptr);
    void* bits{};
    HBITMAP dib = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (dib && bits) {
        auto previous = SelectObject(dc, dib);
        DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
        GdiFlush();
        auto data = static_cast<uint8_t*>(bits);
        pixels.assign(data, data + byteCount);
        bool hasAlpha = false;
        for (size_t i = 3; i < byteCount && !hasAlpha; i += 4)
            hasAlpha = pixels[i] != 0;
        if (!hasAlpha) {
            // Legacy icon without an alpha channel: derive alpha from the AND mask.
            memset(bits, 0, byteCount);
            DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, DI_MASK);
            GdiFlush();
            for (size_t i = 0; i < byteCount; i += 4) {
                const bool transparent = data[i] != 0;
                pixels[i + 3] = transparent ? 0 : 255;
                if (transparent)
                    pixels[i] = pixels[i + 1] = pixels[i + 2] = 0;
            }
        }
        SelectObject(dc, previous);
    }
    if (dib)
        DeleteObject(dib);
    if (dc)
        DeleteDC(dc);
    DestroyIcon(icon);
    if (pixels.empty())
        return nullptr;

    winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap bitmap(size, size);
    auto buffer = bitmap.PixelBuffer();
    memcpy(buffer.data(), pixels.data(), pixels.size());
    bitmap.Invalidate();
    return bitmap;
}
}
