#include "patches.h"
#include "patch_utils.h"
#include "../logger.h"
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

// Loads .png files from SH3 Enhanced Data\Pictures instead of the game's own pictures,
// at their full size. The original is used when there is no .png with the same name.
//  - The startup logos and the PC credits are .bmp files, which the game always
//    shrinks to 512x512.
//  - The other pictures (title screen, inventory items, maps, memos, ...) are textures
//    from pic.arc, loaded into one of five buffers.
namespace sh3e::patches
{
namespace
{
    constexpr std::uint32_t kMaxPictureSize = 4096;

    // Returns a Direct3D texture, or null. The path is relative to the game folder.
    using LoadPictureFunction = void* (__cdecl*)(const char* path, int width, int height);
    LoadPictureFunction g_loadPicture = nullptr;
    void** g_loadedPicture = nullptr; // the loader's own reference, released at its next load
    std::wstring g_gameDirectory;

    struct TextureEntry
    {
        const void* key;
        int count;
        int format;
        int unused[6];
        void** textures;
    };
    using CreateTextureFunction = TextureEntry* (__cdecl*)(std::uint8_t* data, void* palette);
    CreateTextureFunction g_createTexture = nullptr;
    constexpr int kBufferCount = 5;
    constexpr int kPaletteFormat = 41; // D3DFMT_P8
    const int* g_bufferPicture = nullptr;             // which picture each buffer holds, 0 for none
    std::uint8_t* const* g_buffers = nullptr;
    const char* const* g_pictureNames = nullptr;

    std::string ReplacementPath(const char* path)
    {
        std::string name = path;
        const auto slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
            name.erase(0, slash + 1);
        const auto dot = name.find_last_of('.');
        if (dot != std::string::npos)
            name.resize(dot);
        return "SH3 Enhanced Data/Pictures/" + name + ".png";
    }

    bool ReadPngSize(const std::string& relativePath, int& width, int& height)
    {
        const auto path = g_gameDirectory + L"\\" + std::wstring(relativePath.begin(), relativePath.end());
        const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        std::array<std::uint8_t, 24> header{};
        DWORD read = 0;
        const bool complete = ReadFile(file, header.data(), static_cast<DWORD>(header.size()), &read, nullptr) &&
            read == header.size();
        CloseHandle(file);

        constexpr std::array<std::uint8_t, 8> kSignature = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        if (!complete || std::memcmp(header.data(), kSignature.data(), kSignature.size()) != 0)
            return false;

        const auto bigEndian = [&header](std::size_t at)
        {
            return static_cast<std::uint32_t>(header[at]) << 24 | static_cast<std::uint32_t>(header[at + 1]) << 16 |
                static_cast<std::uint32_t>(header[at + 2]) << 8 | header[at + 3];
        };
        const auto pngWidth = bigEndian(16);
        const auto pngHeight = bigEndian(20);
        if (pngWidth == 0 || pngHeight == 0 || pngWidth > kMaxPictureSize || pngHeight > kMaxPictureSize)
            return false;

        width = static_cast<int>(pngWidth);
        height = static_cast<int>(pngHeight);
        return true;
    }

    void* LoadReplacement(const char* path)
    {
        const auto replacement = ReplacementPath(path);
        int width = 0;
        int height = 0;
        if (!ReadPngSize(replacement, width, height))
            return nullptr;
        void* const texture = g_loadPicture(replacement.c_str(), width, height);
        if (texture)
            log::Write("INFO", "[Pictures] Loaded " + replacement + " at " + std::to_string(width) + "x" +
                std::to_string(height) + ".");
        else
            log::Write("WARN", "[Pictures] Could not load " + replacement + "; using the original picture.");
        return texture;
    }

    void* __cdecl LoadPicture(const char* path, int width, int height)
    {
        if (void* const texture = LoadReplacement(path))
            return texture;
        return g_loadPicture(path, width, height);
    }

    // The path of the picture this texture data belongs to, or null.
    const char* PicturePath(const std::uint8_t* data)
    {
        for (int i = 0; i < kBufferCount; ++i)
        {
            if (!g_buffers[i] || g_bufferPicture[i] <= 0)
                continue;
            const auto* const file = g_buffers[i] + 0x40;
            std::uint32_t offset = 0;
            std::memcpy(&offset, file + 8, sizeof(offset));
            if (data == file + offset)
                return g_pictureNames[g_bufferPicture[i]];
        }
        return nullptr;
    }

    TextureEntry* __cdecl CreateTexture(std::uint8_t* data, void* palette)
    {
        auto* const entry = g_createTexture(data, palette);
        // Palette pictures are converted to full color when the graphics card has no palette
        // textures. They have room for a second palette, but only the first is made here.
        if (!entry || entry->format == kPaletteFormat || entry->count < 1)
            return entry;
        const auto* const path = PicturePath(data);
        if (!path)
            return entry;

        // Take the new texture from the loader, so that it neither releases it nor the
        // logo or credits picture it may still hold.
        void* const held = *g_loadedPicture;
        *g_loadedPicture = nullptr;
        void* const texture = LoadReplacement(path);
        *g_loadedPicture = held;
        if (!texture)
            return entry;

        if (auto* const original = static_cast<IUnknown*>(entry->textures[0]))
            original->Release();
        entry->textures[0] = texture;
        return entry;
    }
}

bool InstallCustomPictures(HMODULE executable, const std::wstring& gameDirectory)
{
    constexpr std::uintptr_t kLoadPicture = 0x1E9BD0;
    constexpr std::array<std::uint8_t, 8> kLoadPictureBytes = { 0xF6, 0x05, 0x58, 0xC2, 0xBC, 0x00, 0x01, 0x75 };
    struct Call
    {
        std::uintptr_t rva;
        std::array<std::uint8_t, 5> bytes;
    };
    constexpr std::uintptr_t kLoadedPicture = 0x7CC254;
    constexpr std::uintptr_t kCreateTexture = 0x0941C0;
    constexpr std::uintptr_t kBufferPicture = 0x7B30D4;
    constexpr std::uintptr_t kBuffers = 0x7B30E8;
    constexpr std::uintptr_t kPictureNames = 0x2D0A48;
    constexpr std::array<Call, 3> kCalls = {{
        { 0x1D730A, { 0xE8, 0xC1, 0x28, 0x01, 0x00 } }, // startup logos
        { 0x19BD73, { 0xE8, 0x58, 0xDE, 0x04, 0x00 } }, // PC credits
        { 0x094939, { 0xE8, 0x82, 0xF8, 0xFF, 0xFF } }, // pictures from pic.arc
    }};

    if (!executable)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(executable);
    bool matches = std::memcmp(reinterpret_cast<const void*>(base + kLoadPicture), kLoadPictureBytes.data(),
        kLoadPictureBytes.size()) == 0;
    for (const auto& call : kCalls)
        matches = matches && std::memcmp(reinterpret_cast<const void*>(base + call.rva), call.bytes.data(), call.bytes.size()) == 0;
    if (!matches)
    {
        log::Write("WARN", "[Pictures] The game code did not match.");
        return false;
    }

    g_gameDirectory = gameDirectory;
    g_loadPicture = reinterpret_cast<LoadPictureFunction>(base + kLoadPicture);
    g_loadedPicture = reinterpret_cast<void**>(base + kLoadedPicture);
    g_createTexture = reinterpret_cast<CreateTextureFunction>(base + kCreateTexture);
    g_bufferPicture = reinterpret_cast<const int*>(base + kBufferPicture);
    g_buffers = reinterpret_cast<std::uint8_t* const*>(base + kBuffers);
    g_pictureNames = reinterpret_cast<const char* const*>(base + kPictureNames);
    const std::array<const void*, 3> hooks = {
        reinterpret_cast<const void*>(&LoadPicture),
        reinterpret_cast<const void*>(&LoadPicture),
        reinterpret_cast<const void*>(&CreateTexture),
    };
    for (std::size_t i = 0; i < kCalls.size(); ++i)
    {
        const auto& call = kCalls[i];
        std::array<std::uint8_t, 5> patch{};
        if (!detail::EncodeRelativeJump(patch.data(), base + call.rva, hooks[i]))
            return false;
        patch[0] = 0xE8; // keep it a call
        if (!WriteMemory(base + call.rva, patch.data(), patch.size()))
        {
            log::Write("ERROR", "[Pictures] Could not patch the picture loader.");
            return false;
        }
    }

    log::Write("INFO", "[Pictures] Pictures can load from SH3 Enhanced Data\\Pictures.");
    return true;
}
}
