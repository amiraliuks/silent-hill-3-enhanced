#pragma once
#include <Windows.h>
#include <wincodec.h>
#include <cstdint>
#include <string>
#include <vector>

// The achievement popup's look and placement. Shared by the plugin, which draws
// it in the game, and the Configuration Tool, which shows a preview of it.
namespace sh3e::popup
{
    // Values of the AchievementPosition setting.
    enum Position : int { kBottomRight = 0, kBottomLeft = 1, kTopRight = 2, kTopLeft = 3 };
    constexpr int kPositionCount = 4;
    constexpr bool PlacedLeft(int position) { return position == kBottomLeft || position == kTopLeft; }
    constexpr bool PlacedTop(int position) { return position == kTopRight || position == kTopLeft; }

    // The image is drawn at twice its size on a 1080p screen.
    constexpr int kImageWidth = 760;
    constexpr int kImageHeight = 192;
    constexpr float kWidthAt1080 = 380.0f;
    constexpr float kHeightAt1080 = 96.0f;
    constexpr float kMarginAt1080 = 24.0f;

    // kImageWidth x kImageHeight, BGRA with straight alpha; empty on failure.
    // Without a readable icon file, a plain gold disc is drawn.
    std::vector<std::uint32_t> Compose(IWICImagingFactory* imaging, const std::wstring& iconPath,
        bool trophy, const wchar_t* name, const wchar_t* description);

    struct Placement
    {
        float left, top, width, height;
        float hidden; // vertical offset that moves the popup off the nearest edge
    };
    Placement Place(int position, float areaLeft, float areaTop, float areaWidth, float areaHeight);
}
