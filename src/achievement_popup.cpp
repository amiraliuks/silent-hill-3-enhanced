#include "achievement_popup.h"
#include <algorithm>
#include <cmath>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "gdi32.lib")

namespace sh3e::popup
{
namespace
{
    // The icon as premultiplied BGRA, or empty if it is missing or unreadable.
    std::vector<std::uint32_t> LoadIconPixels(IWICImagingFactory* imaging, const std::wstring& path, UINT size)
    {
        std::vector<std::uint32_t> pixels;
        if (!imaging || path.empty())
            return pixels;

        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* frame = nullptr;
        IWICFormatConverter* converter = nullptr;
        IWICBitmapScaler* scaler = nullptr;
        if (SUCCEEDED(imaging->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) &&
            SUCCEEDED(imaging->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
            SUCCEEDED(imaging->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(converter, size, size, WICBitmapInterpolationModeFant)))
        {
            pixels.resize(static_cast<std::size_t>(size) * size);
            if (FAILED(scaler->CopyPixels(nullptr, size * 4, size * size * 4, reinterpret_cast<BYTE*>(pixels.data()))))
                pixels.clear();
        }

        if (scaler) scaler->Release();
        if (converter) converter->Release();
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        return pixels;
    }

    std::uint32_t Mix(std::uint32_t a, std::uint32_t b, float t)
    {
        const auto channel = [&](int shift)
        {
            const float x = static_cast<float>((a >> shift) & 0xFF);
            const float y = static_cast<float>((b >> shift) & 0xFF);
            return static_cast<std::uint32_t>(std::lround(x + (y - x) * t)) << shift;
        };
        return channel(0) | channel(8) | channel(16);
    }

    // Distance from a point to the edge of a rounded rectangle (negative inside).
    float RoundedRectDistance(float x, float y, float left, float top, float width, float height, float radius)
    {
        const float qx = std::fabs(x - (left + width * 0.5f)) - (width * 0.5f - radius);
        const float qy = std::fabs(y - (top + height * 0.5f)) - (height * 0.5f - radius);
        const float ox = (std::max)(qx, 0.0f);
        const float oy = (std::max)(qy, 0.0f);
        return std::sqrt(ox * ox + oy * oy) + (std::min)((std::max)(qx, qy), 0.0f) - radius;
    }

    void DrawLabel(HDC dc, const wchar_t* text, int height, int weight, COLORREF color, RECT rect)
    {
        const HFONT font = CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        const HGDIOBJ previous = SelectObject(dc, font);
        SetTextColor(dc, color);
        DrawTextW(dc, text, -1, &rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, previous);
        DeleteObject(font);
    }
}

std::vector<std::uint32_t> Compose(IWICImagingFactory* imaging, const std::wstring& iconPath,
    bool trophy, const wchar_t* name, const wchar_t* description)
{
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = kImageWidth;
    info.bmiHeader.biHeight = -kImageHeight; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    const HDC dc = CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    const HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bitmap || !bits)
    {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return {};
    }
    const HGDIOBJ previousBitmap = SelectObject(dc, bitmap);
    auto* pixels = static_cast<std::uint32_t*>(bits);

    // Dark panel with a soft vertical gradient and a thin border.
    constexpr float radius = 12.0f;
    constexpr float border = 2.0f;
    std::vector<float> coverage(static_cast<std::size_t>(kImageWidth) * kImageHeight);
    for (int y = 0; y < kImageHeight; ++y)
    {
        const std::uint32_t fill = Mix(0x2A2F37, 0x191C21, static_cast<float>(y) / (kImageHeight - 1));
        for (int x = 0; x < kImageWidth; ++x)
        {
            const float distance = RoundedRectDistance(x + 0.5f, y + 0.5f, 0.0f, 0.0f,
                static_cast<float>(kImageWidth), static_cast<float>(kImageHeight), radius);
            const float edge = std::clamp(distance + border + 0.5f, 0.0f, 1.0f);
            pixels[y * kImageWidth + x] = Mix(fill, 0x454C57, edge);
            coverage[y * kImageWidth + x] = std::clamp(0.5f - distance, 0.0f, 1.0f);
        }
    }

    // Icon, or a plain gold disc when no icon file is present.
    constexpr int iconSize = 144;
    constexpr int iconLeft = 24;
    constexpr int iconTop = (kImageHeight - iconSize) / 2;
    const auto icon = LoadIconPixels(imaging, iconPath, iconSize);
    for (int y = 0; y < iconSize; ++y)
    {
        for (int x = 0; x < iconSize; ++x)
        {
            auto& destination = pixels[(iconTop + y) * kImageWidth + iconLeft + x];
            if (!icon.empty())
            {
                const std::uint32_t source = icon[y * iconSize + x];
                const std::uint32_t alpha = source >> 24;
                const auto channel = [&](int shift)
                {
                    const std::uint32_t value = ((source >> shift) & 0xFF) + (((destination >> shift) & 0xFF) * (255 - alpha) + 127) / 255;
                    return (std::min)(value, 255u) << shift;
                };
                destination = channel(0) | channel(8) | channel(16);
            }
            else
            {
                const float distance = RoundedRectDistance(x + 0.5f, y + 0.5f, 0.0f, 0.0f,
                    static_cast<float>(iconSize), static_cast<float>(iconSize), iconSize * 0.5f);
                const float t = std::clamp(0.5f - distance, 0.0f, 1.0f);
                destination = Mix(destination & 0xFFFFFF, Mix(0xE2C25A, 0x9C7A22, static_cast<float>(y) / iconSize), t);
            }
        }
    }

    // Text. GDI clears the alpha of the pixels it draws, so alpha is set afterwards.
    SetBkMode(dc, TRANSPARENT);
    constexpr int textLeft = iconLeft + iconSize + 24;
    constexpr int textRight = kImageWidth - 24;
    const wchar_t* header = trophy ? L"You have earned a trophy." : L"Achievement unlocked";
    DrawLabel(dc, header, 26, FW_NORMAL, RGB(0xA7, 0xB0, 0xBB), { textLeft, 35, textRight, 71 });
    DrawLabel(dc, name, 36, FW_SEMIBOLD, RGB(0xF4, 0xF6, 0xF8), { textLeft, 71, textRight, 121 });
    DrawLabel(dc, description, 25, FW_NORMAL, RGB(0xB4, 0xBC, 0xC6), { textLeft, 121, textRight, 157 });
    GdiFlush();

    std::vector<std::uint32_t> popup(static_cast<std::size_t>(kImageWidth) * kImageHeight);
    for (std::size_t i = 0; i < popup.size(); ++i)
    {
        const auto alpha = static_cast<std::uint32_t>(std::lround(coverage[i] * 245.0f));
        popup[i] = (pixels[i] & 0xFFFFFF) | (alpha << 24);
    }

    SelectObject(dc, previousBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return popup;
}

Placement Place(int position, float areaLeft, float areaTop, float areaWidth, float areaHeight)
{
    const float scale = areaHeight / 1080.0f;
    const float margin = kMarginAt1080 * scale;
    Placement place{};
    place.width = kWidthAt1080 * scale;
    place.height = kHeightAt1080 * scale;
    place.left = PlacedLeft(position) ? areaLeft + margin : areaLeft + areaWidth - place.width - margin;
    place.top = PlacedTop(position) ? areaTop + margin : areaTop + areaHeight - place.height - margin;
    place.hidden = PlacedTop(position) ? -(place.height + margin) : place.height + margin;
    return place;
}
}
