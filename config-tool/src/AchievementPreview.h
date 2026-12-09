#pragma once
#include <windows.h>
#include <string>

// Shows how the achievement popup looks in the game: a screenshot with the popup
// in the chosen corner, and a close-up of the popup beside it.
struct AchievementPreview
{
    bool enabled = true;
    bool trophy = false;    // PlayStation 3 wording instead of Xbox 360
    int position = 0;       // AchievementPosition value
    std::wstring iconPath;  // icon file from the game folder; may be missing
};

void DrawAchievementPreview(HINSTANCE instance, const DRAWITEMSTRUCT& item, const AchievementPreview& preview);
