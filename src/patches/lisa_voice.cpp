#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

// The PC version replaced the sound of the hospital film scene (huxx), which cut
// Lisa's voice. Plays SH3 Enhanced Data\Videos\huxx.000, a copy with the PS2 sound,
// in its place. The game shows its own subtitles over either one.
namespace sh3e::patches
{
namespace
{
    constexpr char kVideo[] = "SH3 Enhanced Data/Videos/huxx.000"; // relative to the game folder

    using OpenVideoFunction = int (__cdecl*)(const char* path); // returns 0 when it worked
    OpenVideoFunction g_openVideo = nullptr;

    bool IsHospitalVideo(const char* path)
    {
        constexpr char kName[] = "huxx.000";
        constexpr std::size_t kLength = sizeof(kName) - 1;
        const auto length = path ? std::strlen(path) : 0;
        return length >= kLength && _stricmp(path + length - kLength, kName) == 0;
    }

    int __cdecl OpenVideo(const char* path)
    {
        if (IsHospitalVideo(path))
        {
            if (g_openVideo(kVideo) == 0)
            {
                log::Write("INFO", "[Lisa's voice] Playing the hospital scene with the PS2 sound.");
                return 0;
            }
            log::Write("WARN", "[Lisa's voice] Could not play SH3 Enhanced Data\\Videos\\huxx.000; using the original video.");
        }
        return g_openVideo(path);
    }
}

bool InstallLisaVoice(HMODULE executable, const std::wstring& gameDirectory)
{
    constexpr std::uintptr_t kOpenVideo = 0x004B40;
    constexpr std::uintptr_t kCall = 0x19CA25;
    constexpr std::array<std::uint8_t, 5> kCallBytes = { 0xE8, 0x16, 0x81, 0xE6, 0xFF };

    const auto attributes = GetFileAttributesW((gameDirectory + L"\\SH3 Enhanced Data\\Videos\\huxx.000").c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        log::Write("INFO", "[Lisa's voice] SH3 Enhanced Data\\Videos\\huxx.000 was not found; the hospital scene keeps the PC sound.");
        return true;
    }

    if (!executable)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(executable);
    std::array<std::uint8_t, 5> patch{};
    if (std::memcmp(reinterpret_cast<const void*>(base + kCall), kCallBytes.data(), kCallBytes.size()) != 0 ||
        !detail::EncodeRelativeJump(patch.data(), base + kCall, reinterpret_cast<const void*>(&OpenVideo)))
        return false;

    patch[0] = 0xE8; // keep it a call
    g_openVideo = reinterpret_cast<OpenVideoFunction>(base + kOpenVideo);
    if (!WriteMemory(base + kCall, patch.data(), patch.size()))
        return false;

    log::Write("INFO", "[Lisa's voice] The hospital scene will use the PS2 sound.");
    return true;
}
}
