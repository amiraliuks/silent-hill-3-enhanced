#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sh3e::patches
{
namespace
{
    float g_zeroFloat = 0.0f;
    float g_horizontalFovScale = 0.88f;
    float g_verticalFovScale = 1.0f;
    using detail::EncodeRelativeJump;
    using detail::Hex;
    using detail::RedirectFloatOperand;

    bool PatchFloatLoadAndReturn(std::uintptr_t address, const float* value)
    {
        const auto pointer = reinterpret_cast<std::uintptr_t>(value);
        if (pointer > UINT32_MAX)
            return false;

        // Load the replacement x87 value and return from the game's scalar helper.
        std::array<std::uint8_t, 7> code{ 0xD9, 0x05, 0, 0, 0, 0, 0xC3 };
        const auto pointer32 = static_cast<std::uint32_t>(pointer);
        std::memcpy(code.data() + 2, &pointer32, sizeof(pointer32));
        return sh3e::WriteMemory(address, code.data(), code.size());
    }

    // ------------------------------------------------------------------
    // 2D layout. Adapted from ThirteenAG's Silent Hill 3 Fusion Fix (MIT).
    //
    // The game lays out all 2D on the PS2's 512x448 screen (1/16 pixel units,
    // centre at 2048) and converts it to pixels of the current target with two
    // functions. Natively they spread 512 units across the full target width,
    // which stretches menus, text and the HUD on widescreen. Here interface 2D
    // goes into a centred 4:3 area, while effects positioned from the 3D view
    // (lens flares, haze, fog layer, particles) and full-screen fades keep
    // using the whole width.
    //
    // The render target does not always have the window's shape (the game can
    // pick a square 4096x4096 target that is then stretched to the window), so
    // the 4:3 share of the width comes from the window's aspect ratio, not the
    // target's.
    // ------------------------------------------------------------------
    using IntFunction = int(__cdecl*)();
    using ScaleConditionFunction = int(__cdecl*)(int);
    using DrawSpriteFunction = float*(__cdecl*)(std::uint8_t*);

    enum class Layout2D { Interface, Stretch, Fill, FillWidePicture };
    Layout2D g_layout = Layout2D::Interface;
    IntFunction g_targetWidth = nullptr;
    IntFunction g_targetHeight = nullptr;
    IntFunction g_displayWidth = nullptr;
    IntFunction g_getMouseX = nullptr;
    DrawSpriteFunction g_originalDrawSprite = nullptr;
    float g_hudScale = 1.0f;            // share of the width covered by the centred 4:3 area
    float g_mouseOffset = 0.0f;
    float* g_cursorX = nullptr;
    void* g_cursorWidthReturn = nullptr;
    void* g_cursorStoreReturn = nullptr;
    void* g_healthCrossReturn = nullptr;

    // The game's 3D view scale: "push 2; call cond; ...; fld [A]; ret" or
    // "fld [B]; fmul [C]; ret". One function for X, one for Y. The values
    // change at run time (zoom effects, camera modes), so they are read live.
    struct NativeScale
    {
        ScaleConditionFunction condition = nullptr;
        const float* a = nullptr;
        const float* b = nullptr;
        const float* c = nullptr;
        float Read() const { return condition(2) ? *a : *b * *c; }
    };
    NativeScale g_nativeScaleX;
    NativeScale g_nativeScaleY;

    // Settings from the INI.
    int g_cutsceneBorders = 0;          // 0 none, 1 top and bottom, 2 4:3 sides, 3 both
    bool g_fillPictures = false;        // full-screen pictures fill the screen
    float g_aspect = 16.0f / 9.0f;      // window aspect ratio
    float g_fovFactor = 1.0f;           // gameplay field of view multiplier

    // Game state read by the field of view multiplier. It only applies to
    // free gameplay; everything else keeps the game's framing.
    struct GameState
    {
        const float* projectionDistance = nullptr;
        std::uint8_t* const* player = nullptr;
        const std::uint8_t* aiming = nullptr;
        const std::int32_t* eventId = nullptr;      // -1 = no event script
        const std::int32_t* cameraMode = nullptr;   // 0 = gameplay camera
        const std::uint32_t* cameraFlags = nullptr; // bits 0/1: a script places the camera
        const std::uint8_t* renderMode = nullptr;   // 2 = in-engine cutscene
        const std::uint8_t* pauseActive = nullptr;
    };
    GameState g_state;
    bool g_fovActive = false;

    // Logos and credits pictures: full-target quads pulled into the 4:3 area.
    std::array<std::uintptr_t, 4> g_logoLeftEdges{};
    float g_logoRightInset = 0.5f;      // subtracted from the target width for the right edge
    volatile LONG g_logoTargetWidth = 0;
    bool g_logosInstalled = false;

    // Memos, notes and event pictures go through one routine that draws a
    // 512x512 square sprite holding 384 lines of artwork between black bands.
    bool g_drawingMemo = false;
    using PictureFunction = void(__cdecl*)(int, int, float);
    PictureFunction g_originalPicture = nullptr;

    // Share of the target's width and height that the 512x448 screen covers.
    // Worked out in window terms, because the target may be square and
    // stretched to the window afterwards.
    void Box(Layout2D layout, float& width, float& height)
    {
        switch (layout)
        {
        case Layout2D::Stretch:
            width = 1.0f;
            height = 1.0f;
            break;
        case Layout2D::Fill:
        case Layout2D::FillWidePicture:
        {
            const float shape = layout == Layout2D::FillWidePicture ? 14.0f / 9.0f : 4.0f / 3.0f;
            width = (std::max)(1.0f, shape / g_aspect);
            height = width * g_aspect * 0.75f;
            break;
        }
        default:
            width = g_hudScale;
            height = 1.0f;
            break;
        }
    }

    float MapX(Layout2D layout, int gs)
    {
        float boxWidth = 1.0f, boxHeight = 1.0f;
        Box(layout, boxWidth, boxHeight);
        const float width = static_cast<float>(g_targetWidth());
        return width * 0.5f + (static_cast<float>(gs) / 16.0f - 2048.0f) * width * boxWidth / 512.0f;
    }

    float MapY(Layout2D layout, int gs)
    {
        float boxWidth = 1.0f, boxHeight = 1.0f;
        Box(layout, boxWidth, boxHeight);
        const float height = static_cast<float>(g_targetHeight());
        return height * 0.5f + (static_cast<float>(gs) / 16.0f - 2048.0f) * height * boxHeight / 448.0f;
    }

    float __cdecl GsX(int gs) { return MapX(g_layout, gs); }
    float __cdecl GsY(int gs) { return MapY(g_layout, gs); }
    float __cdecl GsStretchX(int gs) { return MapX(Layout2D::Stretch, gs); }
    float __cdecl GsStretchY(int gs) { return MapY(Layout2D::Stretch, gs); }

    float GameplayFactor(float nativeX);

    // Hor+: the same vertical view as 4:3, wider to the sides. The field of
    // view multiplier then widens or narrows both together.
    float __cdecl ScaleX()
    {
        const float native = g_nativeScaleX.Read();
        return native * g_hudScale / GameplayFactor(native);
    }

    float __cdecl ScaleY()
    {
        return g_nativeScaleY.Read() / GameplayFactor(g_nativeScaleX.Read());
    }

    // The game's own value, for 2D laid out in the 4:3 area (cursor, picked-up item).
    float __cdecl NativeScaleX() { return g_nativeScaleX.Read(); }

    // Sprite layout (only the fields used here):
    //   +0x0C..+0x1A  int16 corners, 1/16 pixel from the screen centre
    //   +0x2C..+0x2F  colour R, G, B, A (used when flag 0x10 is set)
    //   +0x40         draw priority
    //   +0x42         flags: 0x01 textured, 0x10 own colour, 0x80 four free corners,
    //                 0x200 line
    constexpr std::size_t kSpriteSize = 0x44;

    // A full-screen 4:3 picture leaves the sides uncovered, so anything the
    // game drew behind it (for example the brown layer behind Options during
    // play) shows there. Draw black strips beside the picture, at its draw
    // priority and with its transparency, so the sides match the main menu.
    void DrawPictureSides(const std::uint8_t* picture)
    {
        std::array<std::uint8_t, kSpriteSize> bar{};
        std::memcpy(bar.data(), picture, bar.size());

        auto flags = *reinterpret_cast<const std::uint16_t*>(bar.data() + 0x42);
        flags = static_cast<std::uint16_t>((flags & ~(0x01 | 0x04 | 0x80 | 0x200)) | 0x10);
        std::memcpy(bar.data() + 0x42, &flags, sizeof(flags));
        bar[0x2C] = bar[0x2D] = bar[0x2E] = 0;

        const auto setRect = [&bar](int x0, int y0, int x1, int y1)
        {
            const std::int16_t values[4] = { static_cast<std::int16_t>(x0), static_cast<std::int16_t>(y0),
                static_cast<std::int16_t>(x1), static_cast<std::int16_t>(y1) };
            std::memcpy(bar.data() + 0x0C, values, sizeof(values));
        };

        // In full-width units the picture spans +/-(256 * 16 * hudScale).
        // Reach half a PS2 pixel under it so no seam shows at the edge.
        const int inner = static_cast<int>(std::lround(256.0f * 16.0f * g_hudScale)) - 8;
        constexpr int outer = 256 * 16 + 16;
        constexpr int top = -224 * 16 - 16;
        constexpr int bottom = 224 * 16 + 16;

        const auto saved = g_layout;
        g_layout = Layout2D::Stretch;
        setRect(-outer, top, -inner, bottom);
        g_originalDrawSprite(bar.data());
        setRect(inner, top, outer, bottom);
        g_originalDrawSprite(bar.data());
        g_layout = saved;
    }

    // Untextured sprites that cover the whole screen are fades, flashes and
    // black backdrops; they must keep covering the full width.
    float* __cdecl DrawSpriteHook(std::uint8_t* sprite)
    {
        const auto coord = [sprite](int offset) { return static_cast<int>(*reinterpret_cast<std::int16_t*>(sprite + offset)); };
        const auto flags = *reinterpret_cast<std::uint16_t*>(sprite + 0x42);
        int x0 = coord(12), y0 = coord(14), x1 = coord(16), y1 = coord(18);
        if (flags & 0x80)
        {
            x0 = (std::min)({ coord(12), coord(16), coord(20), coord(24) });
            x1 = (std::max)({ coord(12), coord(16), coord(20), coord(24) });
            y0 = (std::min)({ coord(14), coord(18), coord(22), coord(26) });
            y1 = (std::max)({ coord(14), coord(18), coord(22), coord(26) });
        }
        if (x0 > x1) std::swap(x0, x1);
        if (y0 > y1) std::swap(y0, y1);

        constexpr int tolerance = 4 * 16;
        const bool textured = (flags & 1) != 0 && (flags & 0x200) == 0;
        const bool covers = x0 <= -256 * 16 + tolerance && x1 >= 256 * 16 - tolerance &&
            y0 <= -224 * 16 + tolerance && y1 >= 224 * 16 - tolerance;

        // A picture as wide as the 4:3 screen and at least as tall. Some, like the
        // Options background, are 512x512 and run past the top and bottom.
        const auto centredSpan = [](int low, int high, int halfPixels)
        {
            return std::abs(low + halfPixels * 16) <= tolerance && std::abs(high - halfPixels * 16) <= tolerance;
        };
        const bool fullWidth = centredSpan(x0, x1, 256);
        const bool fullHeight = y0 <= -224 * 16 + tolerance && y1 >= 224 * 16 - tolerance;
        const bool memoPicture = g_drawingMemo && centredSpan(y0, y1, 256);
        const bool fill = g_fillPictures && textured && fullWidth && g_layout == Layout2D::Interface &&
            (memoPicture || centredSpan(y0, y1, 224));
        const bool fullScreenPicture = textured && fullWidth && fullHeight;
        if (!fill && fullScreenPicture && g_layout == Layout2D::Interface && g_hudScale < 1.0f)
            DrawPictureSides(sprite);

        const auto saved = g_layout;
        if (covers && !textured)
            g_layout = Layout2D::Stretch;
        else if (fill)
            g_layout = memoPicture ? Layout2D::FillWidePicture : Layout2D::Fill;
        const auto result = g_originalDrawSprite(sprite);
        g_layout = saved;
        return result;
    }

    void __cdecl PictureHook(int picture, int priority, float fade)
    {
        const bool saved = g_drawingMemo;
        g_drawingMemo = true;
        g_originalPicture(picture, priority, fade);
        g_drawingMemo = saved;
    }

    // Mouse: the cursor and its hit area follow the centred 4:3 interface.
    int __cdecl MouseX()
    {
        return static_cast<int>(static_cast<float>(g_getMouseX()) - g_mouseOffset);
    }

    int __cdecl MouseBound()
    {
        return static_cast<int>(std::floor(static_cast<float>(g_displayWidth()) * g_hudScale));
    }

    __declspec(naked) void CursorWidthStub()
    {
        // Replaces: fadd dword ptr [cursorX]
        __asm
        {
            push eax
            mov eax, g_cursorX
            fadd dword ptr [eax]
            pop eax
            fmul dword ptr [g_hudScale]
            jmp dword ptr [g_cursorWidthReturn]
        }
    }

    __declspec(naked) void CursorStoreStub()
    {
        // Replaces: fild dword ptr [esp]; fstp dword ptr [cursorX]
        __asm
        {
            fild dword ptr [esp]
            fmul dword ptr [g_hudScale]
            push eax
            mov eax, g_cursorX
            fstp dword ptr [eax]
            pop eax
            jmp dword ptr [g_cursorStoreReturn]
        }
    }

    // Low-health cross: drawn in display pixels across the full width. Keep
    // its shape and pin it to the right edge of the screen.
    void __cdecl HealthCrossAdjust(float x, float* out)
    {
        const float width = static_cast<float>(g_displayWidth());
        *out = x * g_hudScale + width * (1.0f - g_hudScale);
    }

    __declspec(naked) void HealthCrossStub()
    {
        // Replaces: fstp dword ptr [ecx-18h]; fld st(0)
        // The flags from the loop's CMP must survive for the JL that follows.
        __asm
        {
            pushfd
            sub esp, 4
            fstp dword ptr [esp]
            pushad
            lea eax, [ecx - 18h]
            push eax
            push dword ptr [esp + 24h]
            call HealthCrossAdjust
            add esp, 8
            popad
            add esp, 4
            fld st(0)
            popfd
            jmp dword ptr [g_healthCrossReturn]
        }
    }

    void ApplyLogoEdges(int targetWidth)
    {
        if (!g_logosInstalled || targetWidth <= 0)
            return;
        const float margin = static_cast<float>(targetWidth) * (1.0f - g_hudScale) * 0.5f;
        const float left = margin - 0.5f;
        g_logoRightInset = margin + 0.5f;
        for (const auto edge : g_logoLeftEdges)
            sh3e::WriteMemory(edge, &left, sizeof(left));
    }

    bool WriteCall(std::uintptr_t at, const void* function)
    {
        std::uint8_t code[5]{};
        if (!EncodeRelativeJump(code, at, function))
            return false;
        code[0] = 0xE8;
        return sh3e::WriteMemory(at, code, sizeof(code));
    }

    bool WriteJump(std::uintptr_t at, const void* function, std::size_t length)
    {
        std::uint8_t code[32]{};
        if (length < 5 || length > sizeof(code) || !EncodeRelativeJump(code, at, function))
            return false;
        std::memset(code + 5, 0x90, length - 5);
        return sh3e::WriteMemory(at, code, length);
    }

    std::uintptr_t CallTarget(std::uintptr_t at)
    {
        std::int32_t relative = 0;
        std::memcpy(&relative, reinterpret_cast<const void*>(at + 1), sizeof(relative));
        return at + 5 + relative;
    }

    // Copies `stolen` whole instructions to executable memory followed by a
    // jump back, then sends the original entry to `hook`.
    void* HookWithTrampoline(std::uintptr_t target, std::size_t stolen, const void* hook)
    {
        auto* trampoline = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!trampoline)
            return nullptr;
        std::memcpy(trampoline, reinterpret_cast<const void*>(target), stolen);
        bool encoded = EncodeRelativeJump(trampoline + stolen, reinterpret_cast<std::uintptr_t>(trampoline + stolen),
            reinterpret_cast<const void*>(target + stolen));
        if (!encoded)
        {
            VirtualFree(trampoline, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), trampoline, stolen + 5);
        if (!WriteJump(target, hook, stolen))
        {
            VirtualFree(trampoline, 0, MEM_RELEASE);
            return nullptr;
        }
        return trampoline;
    }

    std::optional<PatternMatch> FindOnce(HMODULE executable, const char* signature, const char* name)
    {
        const auto pattern = BytePattern::Parse(signature);
        if (!pattern)
            return std::nullopt;
        const auto matches = FindPattern(executable, *pattern);
        if (matches.size() != 1)
        {
            log::Write("WARN", std::string("[Widescreen 2D] ") + name + " signature must match once; found " +
                std::to_string(matches.size()));
            return std::nullopt;
        }
        return matches.front();
    }

    // Interface in the 4:3 area, effects and fades across the whole width.
    bool InstallInterfaceLayout(HMODULE executable)
    {
        const auto gsx = FindOnce(executable,
            "51 E8 ?? ?? ?? ?? 89 44 24 00 DB 44 24 00 DB 44 24 08 D8 0D ?? ?? ?? ?? D8 25 ?? ?? ?? ?? D8 05 ?? ?? ?? ?? DE C9 D8 0D ?? ?? ?? ?? 59 C3 90 90 "
            "51 E8 ?? ?? ?? ?? 89 44 24 00 DB 44 24 00 DB 44 24 08 D8 0D ?? ?? ?? ?? D8 25 ?? ?? ?? ?? D8 05 ?? ?? ?? ?? DE C9 D8 0D ?? ?? ?? ?? 59 C3 90 90 E9",
            "2D conversion");
        const auto sprite = FindOnce(executable, "83 EC 20 53 55 56 8B 74 24 30 66 8B 4E 42", "Sprite");
        const auto stretchCall1 = FindOnce(executable, "E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 6B C9 1C D9 99", "Full-width call 1");
        const auto stretchCall2 = FindOnce(executable, "E8 ?? ?? ?? ?? D9 5E FC D9 07 D8 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 50", "Full-width call 2");
        if (!gsx || !sprite || !stretchCall1 || !stretchCall2)
            return false;

        const auto gsxAddress = gsx->address;
        const auto gsyAddress = gsxAddress + 0x30;
        if (CallTarget(stretchCall1->address) != gsxAddress || CallTarget(stretchCall2->address) != gsxAddress)
        {
            log::Write("WARN", "[Widescreen 2D] Full-width calls do not reach the 2D conversion; patch skipped.");
            return false;
        }

        // Effects positioned from the 3D view: lens flares, light haze, fog
        // layer and the lens-flare occlusion test. Each function's calls to
        // the 2D conversion are counted before anything is changed.
        struct Effect { const char* signature; std::size_t size; int calls; const char* name; };
        static constexpr Effect effects[] =
        {
            { "83 EC 70 8B 48 0C 8B 50 08 C1 E1 08", 0x1A1, 4, "Lens flare" },
            { "83 EC 70 8B 48 0C 53 8B 9C 24 84 00 00 00", 0x185, 4, "Rotated lens flare" },
            { "55 8B EC 83 E4 F0 81 EC D4 00 00 00 A1 ?? ?? ?? ??", 0xA71, 5, "Light haze" },
            { "55 8B EC 83 E4 F0 83 EC 34 D9 05 ?? ?? ?? ?? A1 ?? ?? ?? ?? D8 25 ?? ?? ?? ?? 89 44 24 30", 0x394, 4, "Fog layer" },
            { "55 8B EC 83 E4 F0 83 EC 74 53 56 57 68 ?? ?? ?? ??", 0x90D, 1, "Lens-flare occlusion" },
        };
        std::vector<std::pair<std::uintptr_t, const void*>> effectCalls;
        for (const auto& effect : effects)
        {
            const auto start = FindOnce(executable, effect.signature, effect.name);
            if (!start)
                return false;
            int xCalls = 0, yCalls = 0;
            for (auto at = start->address; at + 5 <= start->address + effect.size; ++at)
            {
                if (*reinterpret_cast<const std::uint8_t*>(at) != 0xE8)
                    continue;
                const auto target = CallTarget(at);
                if (target == gsxAddress)
                {
                    effectCalls.emplace_back(at, reinterpret_cast<const void*>(&GsStretchX));
                    ++xCalls;
                }
                else if (target == gsyAddress)
                {
                    effectCalls.emplace_back(at, reinterpret_cast<const void*>(&GsStretchY));
                    ++yCalls;
                }
            }
            if (xCalls != effect.calls || yCalls != effect.calls)
            {
                log::Write("WARN", std::string("[Widescreen 2D] ") + effect.name + " has " + std::to_string(xCalls) + "/" +
                    std::to_string(yCalls) + " 2D conversion calls, expected " + std::to_string(effect.calls) + "; patch skipped.");
                return false;
            }
        }

        g_targetWidth = reinterpret_cast<IntFunction>(CallTarget(gsxAddress + 1));
        g_targetHeight = reinterpret_cast<IntFunction>(CallTarget(gsyAddress + 1));

        // Effects first, so they never pass through the 4:3 conversion.
        for (const auto& [at, function] : effectCalls)
        {
            if (!WriteCall(at, function))
            {
                log::Write("ERROR", "[Widescreen 2D] Could not redirect an effect's 2D conversion call.");
                return false;
            }
        }
        if (!WriteCall(stretchCall1->address, &GsStretchX) || !WriteCall(stretchCall2->address, &GsStretchX))
        {
            log::Write("ERROR", "[Widescreen 2D] Could not redirect the full-width conversion calls.");
            return false;
        }

        g_originalDrawSprite = reinterpret_cast<DrawSpriteFunction>(HookWithTrampoline(sprite->address, 6, &DrawSpriteHook));
        if (!g_originalDrawSprite)
        {
            log::Write("ERROR", "[Widescreen 2D] Could not hook the sprite renderer.");
            return false;
        }

        if (!WriteJump(gsxAddress, &GsX, 5) || !WriteJump(gsyAddress, &GsY, 5))
        {
            log::Write("ERROR", "[Widescreen 2D] Could not hook the 2D conversion.");
            return false;
        }

        log::Write("INFO", "[Widescreen 2D] Interface placed in a centred 4:3 area at sh3.exe+" + Hex(gsx->rva) +
            "; " + std::to_string(effectCalls.size()) + " effect calls kept full-width.");
        return true;
    }

    bool InstallNativeScaleCalls(HMODULE executable)
    {
        if (!g_nativeScaleX.condition)
            return false;
        const auto cursor = FindOnce(executable, "E8 ?? ?? ?? ?? D9 9D 9C FE FF FF E8", "Cursor scale");
        const auto item = FindOnce(executable, "E8 ?? ?? ?? ?? D9 9D A0 FE FF FF", "Item scale");
        if (!cursor || !item)
            return false;
        return WriteCall(cursor->address, &NativeScaleX) && WriteCall(item->address, &NativeScaleX);
    }

    bool InstallMouse(HMODULE executable)
    {
        const auto cursorWidth = FindOnce(executable,
            "D8 05 ?? ?? ?? ?? D9 5C 24 04 E8 ?? ?? ?? ?? D8 0D ?? ?? ?? ?? 8B 4C 24 04 68 80 00 00 00 6A 01", "Cursor width");
        const auto cursorStore = FindOnce(executable,
            "DB 44 24 00 D9 1D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 44 24 00 DB 44 24 00 D9 1D ?? ?? ?? ?? 83 C4 14 C3", "Cursor store");
        const auto mouseX = FindOnce(executable, "E8 ?? ?? ?? ?? 8B F0 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 85 C9", "Mouse X");
        const auto mouseBounds = FindOnce(executable, "E8 ?? ?? ?? ?? 8B C8 8B C6 C1 E0 09 99", "Mouse bounds");
        if (!cursorWidth || !cursorStore || !mouseX || !mouseBounds)
            return false;

        float* widthCursor = nullptr;
        float* storeCursor = nullptr;
        std::memcpy(&widthCursor, reinterpret_cast<const void*>(cursorWidth->address + 2), sizeof(widthCursor));
        std::memcpy(&storeCursor, reinterpret_cast<const void*>(cursorStore->address + 6), sizeof(storeCursor));
        if (widthCursor != storeCursor || CallTarget(mouseBounds->address) != reinterpret_cast<std::uintptr_t>(g_displayWidth))
        {
            log::Write("WARN", "[Widescreen 2D] Mouse code did not match the expected layout; mouse left unchanged.");
            return false;
        }

        g_cursorX = widthCursor;
        g_getMouseX = reinterpret_cast<IntFunction>(CallTarget(mouseX->address));
        g_cursorWidthReturn = reinterpret_cast<void*>(cursorWidth->address + 6);
        g_cursorStoreReturn = reinterpret_cast<void*>(cursorStore->address + 10);
        return WriteJump(cursorWidth->address, &CursorWidthStub, 6) &&
            WriteJump(cursorStore->address, &CursorStoreStub, 10) &&
            WriteCall(mouseX->address, &MouseX) &&
            WriteCall(mouseBounds->address, &MouseBound);
    }

    bool InstallHealthCross(HMODULE executable)
    {
        const auto health = FindOnce(executable, "D9 59 E8 D9 C0 D8 48 F8 D9 59 EC 7C DE 6A 01", "Low-health cross");
        if (!health)
            return false;
        g_healthCrossReturn = reinterpret_cast<void*>(health->address + 5);
        return WriteJump(health->address, &HealthCrossStub, 5);
    }

    bool InstallLogos(HMODULE executable)
    {
        const auto logoLeft = FindOnce(executable, "A1 ?? ?? ?? ?? 6A 05 C7 44 24 18", "Logo left");
        const auto logoLeft2 = FindOnce(executable, "C7 44 24 50 ?? ?? ?? ?? C7 44 24 58 ?? ?? ?? ?? C7 44 24 5C ?? ?? ?? ?? C7 44 24 64", "Logo left 2");
        const auto logoRight = FindOnce(executable, "D8 25 ?? ?? ?? ?? 8D 54 24 0C 52 6A 02", "Logo right");
        const auto creditsLeft = FindOnce(executable, "6A 05 C7 44 24 1C", "Credits left");
        const auto creditsLeft2 = FindOnce(executable, "C7 44 24 54 ?? ?? ?? ?? C7 44 24 5C ?? ?? ?? ?? C7 44 24 60 ?? ?? ?? ?? C7 44 24 68", "Credits left 2");
        const auto creditsRight = FindOnce(executable, "D8 25 ?? ?? ?? ?? 8D 4C 24 10 51 6A 02 D9 54 24 34", "Credits right");
        if (!logoLeft || !logoLeft2 || !logoRight || !creditsLeft || !creditsLeft2 || !creditsRight)
            return false;

        g_logoLeftEdges = { logoLeft->address + 11, logoLeft2->address + 4, creditsLeft->address + 6, creditsLeft2->address + 4 };
        for (const auto edge : g_logoLeftEdges)
        {
            float value = 0.0f;
            std::memcpy(&value, reinterpret_cast<const void*>(edge), sizeof(value));
            if (value != -0.5f)
            {
                log::Write("WARN", "[Widescreen 2D] Logo edges did not match the expected values; logos left unchanged.");
                return false;
            }
        }

        // The right edge is "target width - 0.5". Point that subtraction at our
        // inset so the edge lands on the 4:3 area without changing the FPU stack.
        if (!RedirectFloatOperand(*logoRight, &g_logoRightInset) ||
            !RedirectFloatOperand(*creditsRight, &g_logoRightInset))
            return false;

        g_logosInstalled = true;
        ApplyLogoEdges(static_cast<int>(InterlockedCompareExchange(&g_logoTargetWidth, 0, 0)));
        return true;
    }

    bool InstallMemo(HMODULE executable)
    {
        // push ebx; mov ebx,[esp+8]; push ebp; push esi; push edi; push ebx; call ...
        const auto picture = FindOnce(executable,
            "53 8B 5C 24 08 55 56 57 53 E8 ?? ?? ?? ?? 53 8B F0 E8 ?? ?? ?? ?? 53 8B E8", "Memo picture");
        if (!picture)
            return false;
        g_originalPicture = reinterpret_cast<PictureFunction>(HookWithTrampoline(picture->address, 5, &PictureHook));
        return g_originalPicture != nullptr;
    }

    bool InstallWidescreen2D(HMODULE executable)
    {
        const auto displayWidth = FindOnce(executable, "E8 ?? ?? ?? ?? 8B C8 8B C6 C1 E0 09 99", "Display width");
        if (!displayWidth)
            return false;
        g_displayWidth = reinterpret_cast<IntFunction>(CallTarget(displayWidth->address));
        g_mouseOffset = (512.0f / g_hudScale - 512.0f) * 0.5f;

        if (!InstallInterfaceLayout(executable))
            return false;

        // The interface is in place; the rest are separate corrections.
        if (!InstallNativeScaleCalls(executable))
            log::Write("WARN", "[Widescreen 2D] Cursor and picked-up item may be narrower than intended.");
        if (!InstallMouse(executable))
            log::Write("WARN", "[Widescreen 2D] Mouse positions were not moved to the 4:3 area.");
        if (!InstallHealthCross(executable))
            log::Write("WARN", "[Widescreen 2D] Low-health cross was not corrected.");
        if (!InstallLogos(executable))
            log::Write("WARN", "[Widescreen 2D] Logos and credits pictures were not moved to the 4:3 area.");
        if (g_fillPictures && !InstallMemo(executable))
            log::Write("WARN", "[Widescreen 2D] Memo pictures will fill the screen like other pictures.");
        return true;
    }

    // ------------------------------------------------------------------
    // Half-pixel alignment. Direct3D 8 puts pixel centres on whole numbers,
    // so a quad from 0 to the target size samples between texels and blurs
    // the picture by half a pixel. The two full-screen copy quads (the final
    // picture and the frame blend) are moved by -0.5 on every edge.
    // ------------------------------------------------------------------
    float g_halfPixel = 0.5f;
    float* g_presentQuadV0X = nullptr;  // vertices are 24 bytes: x, y, z, rhw, u, v
    float* g_presentQuadV2X = nullptr;
    float* g_presentQuadV2Y = nullptr;
    float* g_presentQuadV3Y = nullptr;
    void* g_presentQuadReturn = nullptr;
    float* g_blendX[4]{};               // colour v0, picture v0, colour v2, picture v2
    float* g_blendY[4]{};               // colour v2, picture v2, colour v3, picture v3
    void* g_blendXReturn = nullptr;
    void* g_blendYReturn = nullptr;

    __declspec(naked) void PresentQuadStub()
    {
        // Replaces: mov [v2.x], edx; mov [v0.x], eax; fst [v3.y]; fstp [v2.y]
        // edx holds the width as a float, st(0) the height.
        __asm
        {
            push eax
            fsub dword ptr [g_halfPixel]
            mov eax, g_presentQuadV3Y
            fst dword ptr [eax]
            mov eax, g_presentQuadV2Y
            fstp dword ptr [eax]
            push edx
            fld dword ptr [esp]
            fsub dword ptr [g_halfPixel]
            mov eax, g_presentQuadV2X
            fst dword ptr [eax]
            mov eax, g_presentQuadV0X
            fstp dword ptr [eax]
            pop edx
            pop eax
            jmp dword ptr [g_presentQuadReturn]
        }
    }

    __declspec(naked) void BlendXStub()
    {
        // Replaces: fst [c0]; fstp [p0]; fst [c2]; fstp [p2] with the width in
        // st(0) and st(1). The untextured colour quad keeps its values.
        __asm
        {
            push eax
            mov eax, g_blendX[0]
            fst dword ptr [eax]
            fstp st(0)
            mov eax, g_blendX[8]
            fst dword ptr [eax]
            fsub dword ptr [g_halfPixel]
            mov eax, g_blendX[4]
            fst dword ptr [eax]
            mov eax, g_blendX[12]
            fstp dword ptr [eax]
            pop eax
            jmp dword ptr [g_blendXReturn]
        }
    }

    __declspec(naked) void BlendYStub()
    {
        __asm
        {
            push eax
            mov eax, g_blendY[0]
            fst dword ptr [eax]
            fstp st(0)
            mov eax, g_blendY[8]
            fst dword ptr [eax]
            fsub dword ptr [g_halfPixel]
            mov eax, g_blendY[4]
            fst dword ptr [eax]
            mov eax, g_blendY[12]
            fstp dword ptr [eax]
            pop eax
            jmp dword ptr [g_blendYReturn]
        }
    }

    void SetFloat(float* at, float value)
    {
        sh3e::WriteMemory(reinterpret_cast<std::uintptr_t>(at), &value, sizeof(value));
    }

    bool InstallHalfPixel(HMODULE executable)
    {
        const auto present = FindOnce(executable, "89 15 ?? ?? ?? ?? A3 ?? ?? ?? ?? D9 15 ?? ?? ?? ?? D9 1D ?? ?? ?? ??", "Present quad");
        const auto blendX = FindOnce(executable, "D9 15 ?? ?? ?? ?? D9 1D ?? ?? ?? ?? D9 15 ?? ?? ?? ?? D9 1D ?? ?? ?? ?? DB", "Blend quad X");
        const auto blendY = FindOnce(executable, "D9 15 ?? ?? ?? ?? D9 1D ?? ?? ?? ?? D9 15 ?? ?? ?? ?? D9 1D ?? ?? ?? ?? 8B 10", "Blend quad Y");
        if (!present || !blendX || !blendY)
            return false;

        const auto operand = [](std::uintptr_t at) { return *reinterpret_cast<float* const*>(at); };
        g_presentQuadV2X = operand(present->address + 2);
        g_presentQuadV0X = operand(present->address + 7);
        g_presentQuadV3Y = operand(present->address + 13);
        g_presentQuadV2Y = operand(present->address + 19);
        for (int i = 0; i < 4; ++i)
        {
            g_blendX[i] = operand(blendX->address + 2 + 6 * i);
            g_blendY[i] = operand(blendY->address + 2 + 6 * i);
        }

        // Check the vertex layout: 4 vertices of 24 bytes for both textured quads.
        constexpr std::ptrdiff_t stride = 6;
        auto* const quad = g_presentQuadV0X;
        auto* const blend = g_blendX[1];
        if (g_presentQuadV2X != quad + 2 * stride || g_presentQuadV2Y != quad + 2 * stride + 1 ||
            g_presentQuadV3Y != quad + 3 * stride + 1 || g_blendX[3] != blend + 2 * stride ||
            g_blendY[1] != blend + 2 * stride + 1 || g_blendY[3] != blend + 3 * stride + 1)
        {
            log::Write("WARN", "[Widescreen] Copy quads did not match the expected layout; half-pixel alignment skipped.");
            return false;
        }

        g_presentQuadReturn = reinterpret_cast<void*>(present->address + 23);
        g_blendXReturn = reinterpret_cast<void*>(blendX->address + 24);
        g_blendYReturn = reinterpret_cast<void*>(blendY->address + 24);
        if (!WriteJump(present->address, &PresentQuadStub, 23) ||
            !WriteJump(blendX->address, &BlendXStub, 24) ||
            !WriteJump(blendY->address, &BlendYStub, 24))
            return false;

        // The near edges are constants the game never writes. Moved only
        // once the far edges are handled, so each quad keeps its size.
        for (auto* base : { quad, blend })
        {
            SetFloat(base + 1, -0.5f);              // v0.y
            SetFloat(base + stride, -0.5f);         // v1.x
            SetFloat(base + stride + 1, -0.5f);     // v1.y
            SetFloat(base + 3 * stride, -0.5f);     // v3.x
        }
        log::Write("INFO", "[Widescreen] Full-screen copies aligned to pixel centres.");
        return true;
    }

    // ------------------------------------------------------------------
    // Smooth final picture. The game draws into its own target, then copies
    // that to the window. One of its display options makes that copy
    // unfiltered, so a target larger than the window loses rows and columns
    // and every edge turns jagged. The copy is filtered whenever it shrinks
    // the picture; otherwise the game's option decides.
    // ------------------------------------------------------------------
    std::uintptr_t g_finalCopyFilter = 0;   // push 1 (MAGFILTER); push 1 (MINFILTER) is 13 bytes later
    int g_windowWidth = 0;
    int g_windowHeight = 0;

    void ApplyFinalCopyFilter(int targetWidth, int targetHeight)
    {
        if (!g_finalCopyFilter)
            return;
        const std::uint8_t filter = targetWidth > g_windowWidth || targetHeight > g_windowHeight ? 2 : 1;
        sh3e::WriteMemory(g_finalCopyFilter + 1, &filter, sizeof(filter));
        sh3e::WriteMemory(g_finalCopyFilter + 14, &filter, sizeof(filter));
    }

    bool InstallSmoothFinalPicture(HMODULE executable, const ScreenState& screen)
    {
        const auto copy = FindOnce(executable,
            "6A 01 6A 10 6A 00 50 FF 91 FC 00 00 00 6A 01 A1 ?? ?? ?? ?? 8B 10 6A 11 6A 00 50 FF 92 FC 00 00 00",
            "Final picture filter");
        if (!copy)
            return false;
        g_windowWidth = screen.width;
        g_windowHeight = screen.height;
        g_finalCopyFilter = copy->address;
        ApplyFinalCopyFilter(g_targetWidth ? g_targetWidth() : 0, g_targetHeight ? g_targetHeight() : 0);
        log::Write("INFO", "[Widescreen] Final picture is smoothed when it is shrunk to the window.");
        return true;
    }

    // ------------------------------------------------------------------
    // Cutscene borders. The cutscene player asks for its letterbox bars every
    // frame; that call marks the frame as a cutscene frame. The game draws the
    // top and bottom bars itself across the whole width (CutsceneBorders 1 and
    // 3). For the 4:3 sides (2 and 3) the sides of the finished frame are
    // cleared to black just before it is shown.
    // ------------------------------------------------------------------
    volatile LONG g_frameCounter = 0;
    volatile LONG g_cutsceneFrame = static_cast<LONG>(0x80000000);
    void* g_cutsceneCallee = nullptr;
    void* g_cutsceneReturn = nullptr;

    __declspec(naked) void CutsceneStub()
    {
        // Replaces: push 6; call bars
        __asm
        {
            push eax
            mov eax, g_frameCounter
            mov g_cutsceneFrame, eax
            pop eax
            push 6
            call dword ptr [g_cutsceneCallee]
            jmp dword ptr [g_cutsceneReturn]
        }
    }

    bool InCutscene()
    {
        return static_cast<std::uint32_t>(g_frameCounter) - static_cast<std::uint32_t>(g_cutsceneFrame) <= 2;
    }

    // Adapted from ThirteenAG's Fusion Fix (MIT). Scales the horizontal view
    // angle by the multiplier, never past 150 degrees unless the game's own
    // view is already wider. Returns how much the scale values shrink.
    float GameplayFactor(float nativeX)
    {
        if (!g_fovActive || InCutscene() || !*g_state.player || *g_state.aiming || *g_state.eventId != -1 ||
            *g_state.cameraMode != 0 || (*g_state.cameraFlags & 3) || *g_state.renderMode == 2 || *g_state.pauseActive)
            return 1.0f;
        // Native projection: width = 512 / base / scaleX, m00 = 2 * distance / width.
        const float horizontal = *g_state.projectionDistance * *g_nativeScaleX.b * nativeX * g_hudScale / 256.0f;
        if (!std::isfinite(horizontal) || horizontal <= 0.0f)
            return 1.0f;
        constexpr float halfLimit = 1.3089969389957472f;
        const float halfAngle = std::atan(1.0f / horizontal);
        const float scaled = (std::min)(halfAngle * g_fovFactor, (std::max)(halfAngle, halfLimit));
        const float factor = std::tan(scaled) * horizontal;
        return std::isfinite(factor) && factor > 0.0f ? factor : 1.0f;
    }

    bool InstallGameState(HMODULE executable)
    {
        const auto player = FindOnce(executable, "FF A1 ?? ?? ?? ?? 89 35 ?? ?? ?? ?? 89 86 80 01 00 00 8B 0D ?? ?? ?? ??", "Player");
        const auto aiming = FindOnce(executable, "A1 ?? ?? ?? ?? 83 EC 08 85 C0 0F 84 ?? ?? ?? ?? 8A 0D ?? ?? ?? ?? 84 C9 0F 84 ?? ?? ?? ??", "Aiming");
        const auto eventId = FindOnce(executable, "E8 ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? 53 52 57 E8 ?? ?? ?? ?? 83 C4 0C 83 F8 FF A3 ?? ?? ?? ?? 89 1D ?? ?? ?? ??", "Event");
        const auto cameraMode = FindOnce(executable, "A1 ?? ?? ?? ?? 83 EC 2C 83 F8 01 0F 84 ?? ?? ?? ?? E8 ?? ?? ?? ?? A1 ?? ?? ?? ?? 83 F8 08", "Camera mode");
        const auto cameraFlags = FindOnce(executable, "A1 ?? ?? ?? ?? 8B 4C 24 0C 83 E0 FB 83 C8 01 85 C9 A3 ?? ?? ?? ?? 74 08 83 C8 04 A3 ?? ?? ?? ??", "Camera flags");
        const auto renderMode = FindOnce(executable, "A2 ?? ?? ?? ?? A2 ?? ?? ?? ?? 74 4D 49", "Render mode");
        const auto pause = FindOnce(executable, "A0 ?? ?? ?? ?? 83 EC 24 84 C0 75 09 B8 01 00 00 00 83 C4 24 C3 C6 05", "Pause");
        const auto projection = FindOnce(executable, "85 C0 74 ?? E8 ?? ?? ?? ?? 51 D9 1C 24 E8 ?? ?? ?? ??", "Projection");
        if (!player || !aiming || !eventId || !cameraMode || !cameraFlags || !renderMode || !pause || !projection)
            return false;

        // The projection setter: mov eax, [esp+4]; mov [distance], eax
        const auto setter = CallTarget(projection->address + 13);
        const auto* setterBytes = reinterpret_cast<const std::uint8_t*>(setter);
        if (setterBytes[0] != 0x8B || setterBytes[1] != 0x44 || setterBytes[2] != 0x24 || setterBytes[3] != 0x04 || setterBytes[4] != 0xA3)
        {
            log::Write("WARN", "[Widescreen] Projection setter did not match the expected code.");
            return false;
        }

        const auto pointerAt = [](std::uintptr_t at) { return *reinterpret_cast<void* const*>(at); };
        g_state.projectionDistance = static_cast<const float*>(pointerAt(setter + 5));
        g_state.player = static_cast<std::uint8_t* const*>(pointerAt(player->address + 8));
        g_state.aiming = static_cast<const std::uint8_t*>(pointerAt(aiming->address + 18));
        g_state.eventId = static_cast<const std::int32_t*>(pointerAt(eventId->address + 26));
        g_state.cameraMode = static_cast<const std::int32_t*>(pointerAt(cameraMode->address + 1));
        g_state.cameraFlags = static_cast<const std::uint32_t*>(pointerAt(cameraFlags->address + 1));
        g_state.renderMode = static_cast<const std::uint8_t*>(pointerAt(renderMode->address + 1));
        g_state.pauseActive = static_cast<const std::uint8_t*>(pointerAt(pause->address + 1));
        return true;
    }

    struct Viewport8 { DWORD x, y, width, height; float minZ, maxZ; };
    struct SurfaceDesc8 { DWORD format, type, usage, pool, size, multiSampleType, width, height; };
    struct Rect8 { LONG x1, y1, x2, y2; };

    using PresentFunction = HRESULT(WINAPI*)(void*, const RECT*, const RECT*, HWND, const RGNDATA*);
    PresentFunction g_originalPresent = nullptr;
    void* g_hookedVtable = nullptr;
    void* g_pendingDevice = nullptr;
    volatile LONG g_presentAttachLock = 0;
    bool g_cutsceneDetection = false;   // cutscene frames are being tracked
    bool g_pillarbox = false;           // CutsceneBorders 2 and 3

    void ClearCutsceneSides(void* device, const RECT* source)
    {
        auto** vtable = *reinterpret_cast<void***>(device);
        using GetBackBuffer = HRESULT(WINAPI*)(void*, UINT, DWORD, void**);
        using GetRenderTarget = HRESULT(WINAPI*)(void*, void**);
        using Release = ULONG(WINAPI*)(void*);
        using GetDesc = HRESULT(WINAPI*)(void*, SurfaceDesc8*);
        using ViewportFunction = HRESULT(WINAPI*)(void*, Viewport8*);
        using Clear = HRESULT(WINAPI*)(void*, DWORD, const Rect8*, DWORD, DWORD, float, DWORD);

        void* backBuffer = nullptr;
        void* target = nullptr;
        if (FAILED(reinterpret_cast<GetBackBuffer>(vtable[16])(device, 0, 0, &backBuffer)) || !backBuffer)
            return;
        const auto release = [](void* surface) { reinterpret_cast<Release>((*reinterpret_cast<void***>(surface))[2])(surface); };
        SurfaceDesc8 desc{};
        const bool described = SUCCEEDED(reinterpret_cast<GetDesc>((*reinterpret_cast<void***>(backBuffer))[8])(backBuffer, &desc));
        const bool drawingToBackBuffer = SUCCEEDED(reinterpret_cast<GetRenderTarget>(vtable[32])(device, &target)) && target == backBuffer;
        if (target)
            release(target);
        release(backBuffer);
        if (!described || !drawingToBackBuffer || desc.width == 0 || desc.height == 0)
            return;

        // The part of the back buffer that reaches the window.
        LONG left = 0, top = 0, right = static_cast<LONG>(desc.width), bottom = static_cast<LONG>(desc.height);
        if (source)
        {
            left = (std::max)(left, source->left);
            top = (std::max)(top, source->top);
            right = (std::min)(right, source->right);
            bottom = (std::min)(bottom, source->bottom);
        }
        if (right <= left || bottom <= top)
            return;
        const LONG side = static_cast<LONG>(static_cast<float>(right - left) * (1.0f - g_hudScale) * 0.5f);
        if (side <= 0)
            return;

        const Rect8 sides[2] = { { left, top, left + side, bottom }, { right - side, top, right, bottom } };
        Viewport8 previous{};
        Viewport8 full{ 0, 0, desc.width, desc.height, 0.0f, 1.0f };
        if (FAILED(reinterpret_cast<ViewportFunction>(vtable[41])(device, &previous)))
            return;
        reinterpret_cast<ViewportFunction>(vtable[40])(device, &full);
        reinterpret_cast<Clear>(vtable[36])(device, 2, sides, 1 /* D3DCLEAR_TARGET */, 0xFF000000, 1.0f, 0);
        reinterpret_cast<ViewportFunction>(vtable[40])(device, &previous);
    }

    HRESULT WINAPI CutscenePresent(void* device, const RECT* source, const RECT* destination,
        HWND overrideWindow, const RGNDATA* dirtyRegion)
    {
        InterlockedIncrement(&g_frameCounter);
        if (g_pillarbox && InCutscene())
            ClearCutsceneSides(device, source);
        return g_originalPresent(device, source, destination, overrideWindow, dirtyRegion);
    }

    // Swaps the device's Present pointer once per vtable. Devices that share
    // the vtable (a recreated device) already run through the hook.
    void AttachCutscenePresent(void* device)
    {
        if (!device || !g_cutsceneDetection || InterlockedCompareExchange(&g_presentAttachLock, 1, 0) != 0)
            return;
        auto** vtable = *reinterpret_cast<void***>(device);
        if (vtable && vtable != g_hookedVtable)
        {
            auto** slot = vtable + 15;
            DWORD oldProtection = 0;
            if (*slot != reinterpret_cast<void*>(&CutscenePresent) &&
                VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &oldProtection))
            {
                g_originalPresent = reinterpret_cast<PresentFunction>(*slot);
                InterlockedExchange(reinterpret_cast<volatile LONG*>(slot),
                    static_cast<LONG>(reinterpret_cast<std::uintptr_t>(&CutscenePresent)));
                VirtualProtect(slot, sizeof(*slot), oldProtection, &oldProtection);
                g_hookedVtable = vtable;
                log::Write("INFO", "[Widescreen] Cutscene tracking attached to Direct3D 8 Present.");
            }
        }
        InterlockedExchange(&g_presentAttachLock, 0);
    }

    bool InstallCutsceneDetection(HMODULE executable)
    {
        const auto cutscene = FindOnce(executable, "6A 06 E8 ?? ?? ?? ?? 66 8B 44 24 08", "Cutscene bars");
        if (!cutscene)
            return false;
        g_cutsceneCallee = reinterpret_cast<void*>(CallTarget(cutscene->address + 2));
        g_cutsceneReturn = reinterpret_cast<void*>(cutscene->address + 7);
        if (!WriteJump(cutscene->address, &CutsceneStub, 7))
            return false;
        g_cutsceneDetection = true;
        AttachCutscenePresent(InterlockedCompareExchangePointer(&g_pendingDevice, nullptr, nullptr));
        return true;
    }

    bool CaptureNativeScale(std::uintptr_t function, NativeScale& scale)
    {
        // push 2; call cond; add esp,4; test eax,eax; jz +7; fld [A]; ret; fld [B]; fmul [C]; ret
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(function);
        if (bytes[12] != 0x74 || bytes[13] != 0x07 || bytes[14] != 0xD9 || bytes[15] != 0x05 || bytes[20] != 0xC3 ||
            bytes[21] != 0xD9 || bytes[22] != 0x05 || bytes[27] != 0xD8 || bytes[28] != 0x0D || bytes[33] != 0xC3)
            return false;
        scale.condition = reinterpret_cast<ScaleConditionFunction>(CallTarget(function + 2));
        std::memcpy(&scale.a, bytes + 16, sizeof(scale.a));
        std::memcpy(&scale.b, bytes + 23, sizeof(scale.b));
        std::memcpy(&scale.c, bytes + 29, sizeof(scale.c));
        return true;
    }

    bool InstallWidescreenAspectFix(HMODULE executable, const Config& config, const sh3e::ScreenState& screen)
    {
        if (screen.aspectRatio <= (4.0f / 3.0f))
            return false;

        g_horizontalFovScale = 0.88f * screen.hudScale;
        g_verticalFovScale = 1.0f;
        g_hudScale = screen.hudScale;
        g_aspect = screen.aspectRatio;
        g_cutsceneBorders = std::clamp(config.cutsceneBorders, 0, 3);
        g_fillPictures = config.fullscreenImages;
        g_fovFactor = std::isfinite(config.fovFactor) ? std::clamp(config.fovFactor, 0.5f, 1.5f) : 1.0f;

        const auto fovPattern = sh3e::BytePattern::Parse(
            "6A 02 E8 ?? ?? ?? ?? 83 C4 04 85 C0 ?? ?? D9 05 ?? ?? ?? ?? C3");
        const auto leftBarPattern = sh3e::BytePattern::Parse(
            "D8 0D ?? ?? ?? ?? DC C0 D9 54 24 0C D9 5C 24 04 E8");
        const auto rightBarPattern = sh3e::BytePattern::Parse(
            "D8 0D ?? ?? ?? ?? A3 ?? ?? ?? ?? A1 ?? ?? ?? ?? 6A 00 D9 5C 24 14");

        if (!fovPattern || !leftBarPattern || !rightBarPattern)
            return false;

        const auto fovMatches = sh3e::FindPattern(executable, *fovPattern);
        const auto leftBarMatches = sh3e::FindPattern(executable, *leftBarPattern);
        const auto rightBarMatches = sh3e::FindPattern(executable, *rightBarPattern);

        if (fovMatches.size() != 2)
        {
            sh3e::log::Write("WARN", "[Widescreen] FOV signatures must match exactly twice; found " +
                std::to_string(fovMatches.size()));
            return false;
        }

        if (leftBarMatches.size() != 1 || rightBarMatches.size() != 1)
        {
            sh3e::log::Write("WARN", "[Widescreen] Side-bar signatures must each match once; found " +
                std::to_string(leftBarMatches.size()) + " and " + std::to_string(rightBarMatches.size()));
            return false;
        }

        // Hor+ field of view: the game's own (live) scale values, widened by
        // the window's shape. Read where they come from before the functions
        // are replaced. If the code is not as expected, fall back to fixed values.
        const bool liveScale = CaptureNativeScale(fovMatches[0].address, g_nativeScaleX) &&
            CaptureNativeScale(fovMatches[1].address, g_nativeScaleY);
        const bool fovInstalled = liveScale
            ? WriteJump(fovMatches[0].address, &ScaleX, 5) && WriteJump(fovMatches[1].address, &ScaleY, 5)
            : PatchFloatLoadAndReturn(fovMatches[0].address, &g_horizontalFovScale) &&
              PatchFloatLoadAndReturn(fovMatches[1].address, &g_verticalFovScale);
        if (!fovInstalled)
        {
            sh3e::log::Write("ERROR", "[Widescreen] Could not install the FOV corrections.");
            return false;
        }
        if (!liveScale)
        {
            g_nativeScaleX = {};
            sh3e::log::Write("WARN", "[Widescreen] View scale code did not match; using a fixed field of view.");
        }

        if (!RedirectFloatOperand(leftBarMatches.front(), &g_zeroFloat) ||
            !RedirectFloatOperand(rightBarMatches.front(), &g_zeroFloat))
        {
            sh3e::log::Write("ERROR", "[Widescreen] Could not remove the side-bar offsets.");
            return false;
        }

        std::ostringstream message;
        message << "[Widescreen] 4:3 side bars removed; aspect=" << std::fixed << std::setprecision(4)
                << screen.aspectRatio << (liveScale ? ", Hor+ field of view from the game's live view scale" : "")
                << ", cutscene borders=" << g_cutsceneBorders << ", fill pictures=" << (g_fillPictures ? "on" : "off");
        sh3e::log::Write("INFO", message.str());

        if (!InstallWidescreen2D(executable))
            sh3e::log::Write("WARN", "[Widescreen 2D] Menus and HUD stay stretched across the full width.");
        if (!InstallHalfPixel(executable))
            sh3e::log::Write("WARN", "[Widescreen] Full-screen copies keep the game's half-pixel offset.");
        if (!InstallSmoothFinalPicture(executable, screen))
            sh3e::log::Write("WARN", "[Widescreen] The final picture is not smoothed; edges may look jagged.");

        // Field of view multiplier: needs the live scale and the game state.
        if (g_fovFactor != 1.0f)
        {
            if (liveScale && InstallGameState(executable))
                g_fovActive = true;
            else
                sh3e::log::Write("WARN", "[Widescreen] FOVFactor could not be applied; the default field of view is used.");
        }

        // Both the 4:3 sides and the field of view multiplier need to know
        // when a cutscene is playing.
        const bool wantSides = (g_cutsceneBorders & 2) != 0;
        if (wantSides || g_fovActive)
        {
            if (InstallCutsceneDetection(executable))
                g_pillarbox = wantSides;
            else
            {
                g_fovActive = false;
                sh3e::log::Write("WARN", "[Widescreen] Cutscenes could not be detected; 4:3 sides and FOVFactor are off.");
            }
        }
        if (g_fovActive)
        {
            std::ostringstream fov;
            fov << "[Widescreen] Gameplay field of view multiplier " << std::fixed << std::setprecision(2) << g_fovFactor << " installed.";
            sh3e::log::Write("INFO", fov.str());
        }
        return true;
    }
}

bool InstallWidescreenPatch(HMODULE executable, const Config& config, const ScreenState& screen)
{
    return InstallWidescreenAspectFix(executable, config, screen);
}

void HookWidescreenDevice(void* device)
{
    if (!device)
        return;
    InterlockedExchangePointer(&g_pendingDevice, device);
    AttachCutscenePresent(device);
}

void NotifyRenderTargetSize(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    InterlockedExchange(&g_logoTargetWidth, width);
    ApplyLogoEdges(width);
    ApplyFinalCopyFilter(width, height);
}
}
