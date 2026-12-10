#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

// Plays videos from SH3 Enhanced Data\Videos instead of the game's own. The original is
// used when there is no file with the same name.
//  - huxx.000 is the hospital film scene. The PC version replaced its sound, which cut
//    Lisa's voice; this copy has the PS2 sound. It has its own setting.
//  - The others are upscaled.
namespace sh3e::patches
{
namespace
{
    constexpr char kFolder[] = "SH3 Enhanced Data/Videos/"; // relative to the game folder
    constexpr char kHospitalVideo[] = "huxx.000";

    using OpenVideoFunction = int (__cdecl*)(const char* path); // returns 0 when it worked
    OpenVideoFunction g_openVideo = nullptr;
    std::wstring g_videoDirectory;
    bool g_upscaledVideos = false;
    bool g_lisaVoice = false;

    bool VideoExists(const std::string& name)
    {
        const auto attributes = GetFileAttributesW((g_videoDirectory + std::wstring(name.begin(), name.end())).c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    int __cdecl OpenVideo(const char* path)
    {
        std::string name = path ? path : "";
        const auto slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
            name.erase(0, slash + 1);

        const bool wanted = _stricmp(name.c_str(), kHospitalVideo) == 0 ? g_lisaVoice : g_upscaledVideos;
        if (wanted && !name.empty() && VideoExists(name))
        {
            const auto replacement = kFolder + name;
            if (g_openVideo(replacement.c_str()) == 0)
            {
                log::Write("INFO", "[Videos] Playing " + replacement + ".");
                return 0;
            }
            log::Write("WARN", "[Videos] Could not play " + replacement + "; using the original video.");
        }
        return g_openVideo(path);
    }
}

bool InstallCustomVideos(HMODULE executable, const std::wstring& gameDirectory, bool upscaledVideos, bool lisaVoice)
{
    constexpr std::uintptr_t kOpenVideo = 0x004B40;
    constexpr std::uintptr_t kCall = 0x19CA25;
    constexpr std::array<std::uint8_t, 5> kCallBytes = { 0xE8, 0x16, 0x81, 0xE6, 0xFF };

    if (!executable)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(executable);
    std::array<std::uint8_t, 5> patch{};
    if (std::memcmp(reinterpret_cast<const void*>(base + kCall), kCallBytes.data(), kCallBytes.size()) != 0 ||
        !detail::EncodeRelativeJump(patch.data(), base + kCall, reinterpret_cast<const void*>(&OpenVideo)))
        return false;

    patch[0] = 0xE8; // keep it a call
    g_openVideo = reinterpret_cast<OpenVideoFunction>(base + kOpenVideo);
    g_videoDirectory = gameDirectory + L"\\SH3 Enhanced Data\\Videos\\";
    g_upscaledVideos = upscaledVideos;
    g_lisaVoice = lisaVoice;
    if (!WriteMemory(base + kCall, patch.data(), patch.size()))
        return false;

    log::Write("INFO", "[Videos] Videos can load from SH3 Enhanced Data\\Videos.");
    return true;
}
}
