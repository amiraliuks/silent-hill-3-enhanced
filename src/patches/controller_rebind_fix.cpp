#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

// While Control Options waits for a new binding, the game treats any stick movement
// as an input, with no dead zone. A button pressed in the same frame then looks like
// two inputs, and the game ignores both. Sticks are rarely perfectly still, so most
// presses were lost. This replaces that check: buttons win, and a stick only counts
// when it is really pushed.
namespace sh3e::patches
{
namespace
{
    constexpr int kNoInput = 300;
    constexpr int kControllerBase = 0x100; // below this, an input is a keyboard key
    // The game's controller input numbers.
    constexpr int kAxisCount = 8;
    constexpr int kFirstPov = 8;
    constexpr int kFirstButton = 12;
    constexpr int kControlCount = 44;
    constexpr int kKeyCount = 256;
    constexpr int kAxisThreshold = 10000; // the game's own value
    constexpr int kPageCount = 3;
    constexpr int kNoSlot = -1;

    // The game's Control Options tables. A row only has slots for the kinds of input
    // it accepts; only the movement page accepts sticks and the d-pad.
    struct BindingSlots
    {
        const char* name;
        std::int32_t message;
        std::int32_t key, axis, pov, button;
    };
    static_assert(sizeof(BindingSlots) == 24);
    struct BindingPage
    {
        const BindingSlots* rows;
        std::int32_t rowCount;
    };

    struct GameInput
    {
        const std::uint8_t* (__cdecl* changedControls)(int player); // one bit per control that changed this frame
        std::uint32_t (__cdecl* controlValue)(int player, int control);
        const std::uint8_t* (__cdecl* changedKeys)();
        int (__cdecl* keyDown)(int key);
        const volatile std::int32_t* restingAxes; // read when the wait starts
        const volatile std::int8_t* row;
        const volatile std::int8_t* page;
        const BindingPage* pages;
    };
    GameInput g_input{};

    bool IsSet(const std::uint8_t* bits, int index)
    {
        return (bits[index >> 3] & (1 << (index & 7))) != 0;
    }

    int __cdecl ReadNewBinding()
    {
        const int page = *g_input.page;
        const int row = *g_input.row;
        if (page < 0 || page >= kPageCount || row < 0 || row >= g_input.pages[page].rowCount)
            return kNoInput;
        const BindingSlots& slots = g_input.pages[page].rows[row];

        const auto* changed = g_input.changedControls(0);
        if (changed && slots.button != kNoSlot)
            for (int control = kFirstButton; control < kControlCount; ++control)
                if (IsSet(changed, control) && g_input.controlValue(0, control) != 0)
                    return kControllerBase + control;

        // A centered d-pad reads 0xFFFF; up reads 0.
        if (changed && slots.pov != kNoSlot)
            for (int control = kFirstPov; control < kFirstButton; ++control)
                if (IsSet(changed, control) && (g_input.controlValue(0, control) & 0xFFFF) != 0xFFFF)
                    return kControllerBase + control;

        if (const auto* keys = g_input.changedKeys())
            for (int key = 1; key < kKeyCount; ++key)
                if (IsSet(keys, key) && g_input.keyDown(key) != 0)
                    return key;

        int result = kNoInput;
        if (changed && slots.axis != kNoSlot)
        {
            int largest = kAxisThreshold - 1;
            for (int axis = 0; axis < kAxisCount; ++axis)
            {
                if (!IsSet(changed, axis))
                    continue;
                const int difference = static_cast<int>(g_input.controlValue(0, axis)) - g_input.restingAxes[axis];
                const int distance = difference < 0 ? -difference : difference;
                if (distance > largest)
                {
                    largest = distance;
                    result = kControllerBase + axis;
                }
            }
        }
        return result;
    }
}

bool InstallControllerRebindFix(HMODULE executable)
{
    struct Expected
    {
        std::uintptr_t rva;
        std::array<std::uint8_t, 8> bytes;
    };
    constexpr std::uintptr_t kReadInputCall = 0x1EE00A;
    constexpr std::array<Expected, 6> kExpected = {{
        { 0x1EE003, { 0xC6, 0x05, 0x5A, 0xC3, 0xBC, 0x00, 0x01, 0xE8 } },
        { kReadInputCall, { 0xE8, 0x11, 0xFA, 0xFF, 0xFF, 0x8B, 0xF0, 0x81 } },
        { 0x12A60, { 0xA1, 0x0C, 0xC1, 0x72, 0x00, 0x81, 0xEC, 0x00 } },
        { 0x12F40, { 0x55, 0x56, 0x8B, 0x35, 0x5C, 0xC1, 0x72, 0x00 } },
        { 0x13050, { 0x8B, 0x0D, 0x0C, 0xC1, 0x72, 0x00, 0x85, 0xC9 } },
        { 0x131B0, { 0x83, 0xEC, 0x5C, 0x53, 0x55, 0x8B, 0x6C, 0x24 } },
    }};

    if (!executable)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(executable);
    for (const auto& expected : kExpected)
        if (std::memcmp(reinterpret_cast<const void*>(base + expected.rva), expected.bytes.data(), expected.bytes.size()) != 0)
        {
            log::Write("WARN", "[Controller rebinding] The game code did not match at sh3.exe+" + detail::Hex(expected.rva) + ".");
            return false;
        }

    g_input.keyDown = reinterpret_cast<decltype(g_input.keyDown)>(base + 0x12A60);
    g_input.changedControls = reinterpret_cast<decltype(g_input.changedControls)>(base + 0x12F40);
    g_input.changedKeys = reinterpret_cast<decltype(g_input.changedKeys)>(base + 0x13050);
    g_input.controlValue = reinterpret_cast<decltype(g_input.controlValue)>(base + 0x131B0);
    g_input.restingAxes = reinterpret_cast<const volatile std::int32_t*>(base + 0x7CC338);
    g_input.row = reinterpret_cast<const volatile std::int8_t*>(base + 0x7CC358);
    g_input.page = reinterpret_cast<const volatile std::int8_t*>(base + 0x7CC359);
    g_input.pages = reinterpret_cast<const BindingPage*>(base + 0x31F810);

    std::array<std::uint8_t, 5> call{};
    if (!detail::EncodeRelativeJump(call.data(), base + kReadInputCall, reinterpret_cast<const void*>(&ReadNewBinding)))
        return false;
    call[0] = 0xE8; // keep it a call
    if (!WriteMemory(base + kReadInputCall, call.data(), call.size()))
    {
        log::Write("ERROR", "[Controller rebinding] Could not patch the button check.");
        return false;
    }

    log::Write("INFO", "[Controller rebinding] Stick movement no longer cancels button presses at sh3.exe+" +
        detail::Hex(kReadInputCall) + ".");
    return true;
}
}
