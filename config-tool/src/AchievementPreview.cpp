#include "AchievementPreview.h"
#include "resource.h"
#include "achievement_popup.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace
{
    struct Image
    {
        int width = 0;
        int height = 0;
        std::vector<std::uint32_t> pixels; // BGRA, premultiplied alpha
    };

    IWICImagingFactory* Imaging()
    {
        static IWICImagingFactory* factory = []
        {
            IWICImagingFactory* created = nullptr;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&created));
            return created;
        }();
        return factory;
    }

    template <typename T>
    void SafeRelease(T*& object)
    {
        if (object)
            object->Release();
        object = nullptr;
    }

    Image Scale(IWICBitmapSource* source, int width, int height)
    {
        Image image;
        IWICBitmapScaler* scaler = nullptr;
        if (source && width > 0 && height > 0 && SUCCEEDED(Imaging()->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(source, width, height, WICBitmapInterpolationModeFant)))
        {
            image.pixels.resize(static_cast<std::size_t>(width) * height);
            if (SUCCEEDED(scaler->CopyPixels(nullptr, width * 4, width * height * 4, reinterpret_cast<BYTE*>(image.pixels.data()))))
            {
                image.width = width;
                image.height = height;
            }
            else
                image.pixels.clear();
        }
        SafeRelease(scaler);
        return image;
    }

    Image Scale(Image& image, int width, int height)
    {
        Image scaled;
        IWICBitmap* bitmap = nullptr;
        if (!image.pixels.empty() && SUCCEEDED(Imaging()->CreateBitmapFromMemory(image.width, image.height,
                GUID_WICPixelFormat32bppPBGRA, image.width * 4, image.width * image.height * 4,
                reinterpret_cast<BYTE*>(image.pixels.data()), &bitmap)))
            scaled = Scale(bitmap, width, height);
        SafeRelease(bitmap);
        return scaled;
    }

    // The game screenshot stored in this program's resources.
    IWICBitmapSource* Screenshot(HINSTANCE instance)
    {
        static IWICBitmap* screenshot = [instance]
        {
            IWICBitmap* loaded = nullptr;
            const HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_ACHIEVEMENT_PREVIEW), RT_RCDATA);
            const HGLOBAL handle = resource ? LoadResource(instance, resource) : nullptr;
            void* const bytes = handle ? LockResource(handle) : nullptr;
            if (!bytes)
                return loaded;

            IWICStream* stream = nullptr;
            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;
            if (SUCCEEDED(Imaging()->CreateStream(&stream)) &&
                SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(bytes), SizeofResource(instance, resource))) &&
                SUCCEEDED(Imaging()->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
                SUCCEEDED(decoder->GetFrame(0, &frame)) &&
                SUCCEEDED(Imaging()->CreateFormatConverter(&converter)) &&
                SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                    nullptr, 0.0, WICBitmapPaletteTypeCustom)))
                Imaging()->CreateBitmapFromSource(converter, WICBitmapCacheOnLoad, &loaded);
            SafeRelease(converter);
            SafeRelease(frame);
            SafeRelease(decoder);
            SafeRelease(stream);
            return loaded;
        }();
        return screenshot;
    }

    Image PopupImage(const AchievementPreview& preview)
    {
        Image image;
        image.pixels = sh3e::popup::Compose(Imaging(), preview.iconPath, preview.trophy,
            L"Hoarder", L"Pick up at least 100 items in SH3.");
        if (image.pixels.empty())
            return image;
        image.width = sh3e::popup::kImageWidth;
        image.height = sh3e::popup::kImageHeight;
        for (auto& pixel : image.pixels)
        {
            const std::uint32_t alpha = pixel >> 24;
            const auto channel = [&](int shift) { return (((pixel >> shift) & 0xFF) * alpha + 127) / 255 << shift; };
            pixel = (alpha << 24) | channel(16) | channel(8) | channel(0);
        }
        return image;
    }

    void Blend(Image& target, const Image& source, int left, int top)
    {
        for (int y = (std::max)(0, -top); y < source.height && top + y < target.height; ++y)
        {
            for (int x = (std::max)(0, -left); x < source.width && left + x < target.width; ++x)
            {
                auto& under = target.pixels[static_cast<std::size_t>(top + y) * target.width + left + x];
                const std::uint32_t over = source.pixels[static_cast<std::size_t>(y) * source.width + x];
                const std::uint32_t keep = 255 - (over >> 24);
                const auto channel = [&](int shift)
                {
                    const std::uint32_t value = ((over >> shift) & 0xFF) + (((under >> shift) & 0xFF) * keep + 127) / 255;
                    return (std::min)(value, 255u) << shift;
                };
                under = channel(16) | channel(8) | channel(0);
            }
        }
    }

    int Round(float value) { return static_cast<int>(std::lround(value)); }
}

void DrawAchievementPreview(HINSTANCE instance, const DRAWITEMSTRUCT& item, const AchievementPreview& preview)
{
    const int width = item.rcItem.right - item.rcItem.left;
    const int height = item.rcItem.bottom - item.rcItem.top;
    if (width <= 0 || height <= 0)
        return;

    const COLORREF face = GetSysColor(COLOR_3DFACE);
    Image canvas{ width, height, std::vector<std::uint32_t>(static_cast<std::size_t>(width) * height,
        (GetRValue(face) << 16) | (GetGValue(face) << 8) | GetBValue(face)) };

    const auto font = reinterpret_cast<HFONT>(SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
    const HGDIOBJ previousFont = font ? SelectObject(item.hDC, font) : nullptr;
    TEXTMETRICW metrics{};
    GetTextMetricsW(item.hDC, &metrics);
    const int labelHeight = metrics.tmHeight + 4;
    const int gap = metrics.tmHeight;

    // Close-up on the right, the screen in the space that is left.
    const int closeUpWidth = width >= 480 ? std::clamp(width * 2 / 5, 200, static_cast<int>(sh3e::popup::kWidthAt1080)) : 0;
    int screenWidth = width - (closeUpWidth ? closeUpWidth + gap : 0);
    int screenHeight = screenWidth * 9 / 16;
    if (screenHeight > height - labelHeight)
    {
        screenHeight = (std::max)(1, height - labelHeight);
        screenWidth = screenHeight * 16 / 9;
    }

    if (Imaging())
    {
        Image popup = preview.enabled ? PopupImage(preview) : Image{};
        Blend(canvas, Scale(Screenshot(instance), screenWidth, screenHeight), 0, labelHeight);

        const auto place = sh3e::popup::Place(preview.position, 0.0f, static_cast<float>(labelHeight),
            static_cast<float>(screenWidth), static_cast<float>(screenHeight));
        Blend(canvas, Scale(popup, Round(place.width), Round(place.height)), Round(place.left), Round(place.top));

        if (closeUpWidth)
            Blend(canvas, Scale(popup, closeUpWidth, closeUpWidth * sh3e::popup::kImageHeight / sh3e::popup::kImageWidth),
                screenWidth + gap, labelHeight);
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(item.hDC, item.rcItem.left, item.rcItem.top, width, height, 0, 0, 0, height,
        canvas.pixels.data(), &info, DIB_RGB_COLORS);

    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, GetSysColor(COLOR_BTNTEXT));
    RECT label{ item.rcItem.left, item.rcItem.top, item.rcItem.left + screenWidth, item.rcItem.top + labelHeight };
    DrawTextW(item.hDC, preview.enabled ? L"On screen" : L"On screen (achievements are off)", -1, &label, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    if (closeUpWidth && preview.enabled)
    {
        label.left = item.rcItem.left + screenWidth + gap;
        label.right = item.rcItem.right;
        DrawTextW(item.hDC, L"Close-up", -1, &label, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (previousFont)
        SelectObject(item.hDC, previousFont);
}
