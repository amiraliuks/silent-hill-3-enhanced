#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <cstdint>
#include <string>

namespace sh3e::patches
{
namespace
{
    float g_zeroFloat = 0.0f;
}

// Hides the game's own top and bottom cutscene bars (CutsceneBorders 0 and 2).
bool InstallCutsceneBordersPatch(HMODULE executable, int mode)
{
    const auto pattern = BytePattern::Parse(
        "D9 05 ?? ?? ?? ?? C7 05 ?? ?? ?? ?? 00 00 00 00 D8 C9");
    if (!pattern)
        return false;

    const auto matches = FindPattern(executable, *pattern);
    if (matches.size() != 1)
    {
        log::Write("WARN", "[Cutscene borders] Signature must match exactly once; found " + std::to_string(matches.size()));
        return false;
    }

    if (!detail::RedirectFloatOperand(matches.front(), &g_zeroFloat))
    {
        log::Write("ERROR", "[Cutscene borders] Could not remove the cutscene border offsets.");
        return false;
    }

    log::Write("INFO", "[Cutscene borders] Top and bottom bars hidden at sh3.exe+" + detail::Hex(matches.front().rva) +
        "; CutsceneBorders=" + std::to_string(mode));
    return true;
}
}
