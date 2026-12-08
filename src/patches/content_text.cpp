#include "patches.h"
#include "../logger.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <limits>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sh3e::patches
{
namespace
{
    using CreateFileAFunction = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    using CreateFileWFunction = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

    CreateFileAFunction g_originalCreateFileA = nullptr;
    CreateFileWFunction g_originalCreateFileW = nullptr;
    HANDLE g_archiveReadyEvent = nullptr;
    volatile LONG g_archiveRedirectWaitTimedOut = 0;
    bool g_fileOpenHooksInstalled = false;
    std::wstring g_overrideArchivePath;
    std::string g_overrideArchivePathA;
    std::vector<std::pair<std::wstring, std::wstring>> g_audioArchiveRedirectsW;
    std::vector<std::pair<std::string, std::string>> g_audioArchiveRedirectsA;
    std::vector<bool> g_audioArchiveRedirectLogged;
    volatile LONG g_firstAudioArchiveOpenTraceStarted = 0;
#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
    std::vector<std::pair<std::wstring, std::wstring>> g_costumeArchiveRedirectsW;
    std::vector<std::pair<std::string, std::string>> g_costumeArchiveRedirectsA;
    std::vector<bool> g_costumeArchiveRedirectLogged;
#endif
    std::mutex g_audioArchiveRedirectLogMutex;

    bool WaitForContentArchiveReady()
    {
        if (!g_archiveReadyEvent)
            return true;
        if (InterlockedCompareExchange(&g_archiveRedirectWaitTimedOut, 0, 0) != 0)
            return false;

        // Setup normally signals well under a second after launch. The limit only
        // keeps the game from freezing if setup ever stalls; after it, this launch
        // sticks with the original archives so it never mixes the two.
        constexpr DWORD kArchiveReadyTimeoutMs = 30000;
        const auto result = WaitForSingleObject(g_archiveReadyEvent, kArchiveReadyTimeoutMs);
        if (result == WAIT_OBJECT_0)
            return true;

        const auto detail = result == WAIT_TIMEOUT
            ? "no signal after " + std::to_string(kArchiveReadyTimeoutMs / 1000) + " seconds"
            : "failed with Win32 error " + std::to_string(GetLastError());
        if (InterlockedExchange(&g_archiveRedirectWaitTimedOut, 1) == 0)
            sh3e::log::Write("WARN", "[Content] Archive redirects were not ready (" + detail + "); using original archives for this launch.");
        return false;
    }

    constexpr std::uint32_t kMessageCount = 371;
    constexpr std::uint32_t kExpectedWishHouseReferences = 23;
    constexpr std::size_t kArchiveTableOffset = 0x10;
    constexpr std::size_t kArchiveRecordSize = 0x10;
    constexpr std::uint8_t kArchiveSignature[] = { 0x07, 0x05, 0x03, 0x20 };
    constexpr std::uint8_t kWishHouseName[] = { '(', 'O', 'P', 'E', 0, '(', 'O', 'U', 'S', 'E' };
    constexpr std::uint8_t kWishHouseReplacement[] = { '7', ')', '3', '(' };
    constexpr std::uint8_t kSewerFirstLine[] = {
        '#','R','R','Y','I','N','G',0,'M','O','R','E',0,'O','F',0,'T','H','E','S','E',0,
        'B','O','T','T','L','E','S',0,'W','O','U','L','D',0,'S','L','O','W',0,'M','E',0,
        'D','O','W','N'
    };
    constexpr std::uint8_t kSewerSecondLine[] = {
        'A','N','D',0,'I',0,'D','O','N',0x07,'T',0,'D','R','I','N','K',0,'W','I','N','E',0,
        'A','N','Y','W','A','Y'
    };

    struct ArchiveRecord
    {
        std::size_t headerOffset;
        std::size_t dataOffset;
        std::size_t size;
    };

    std::uint32_t ReadU32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
    {
        std::uint32_t value = 0;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    void WriteU32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value)
    {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }

    bool ReadArchiveRecords(const std::vector<std::uint8_t>& bytes, std::vector<ArchiveRecord>& records)
    {
        records.clear();
        if (bytes.size() < kArchiveTableOffset || !std::equal(std::begin(kArchiveSignature), std::end(kArchiveSignature), bytes.begin()))
            return false;

        const auto count = ReadU32(bytes, 4);
        if (count != kMessageCount || kArchiveTableOffset + static_cast<std::size_t>(count) * kArchiveRecordSize > bytes.size())
            return false;

        std::size_t previousEnd = kArchiveTableOffset + static_cast<std::size_t>(count) * kArchiveRecordSize;
        records.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index)
        {
            const auto header = kArchiveTableOffset + static_cast<std::size_t>(index) * kArchiveRecordSize;
            const auto offset = ReadU32(bytes, header);
            const auto size = ReadU32(bytes, header + 8);
            const auto uncompressedSize = ReadU32(bytes, header + 12);
            if (offset < previousEnd || offset > bytes.size() || size != uncompressedSize || size > bytes.size() - offset)
                return false;
            records.push_back({ header, offset, size });
            previousEnd = static_cast<std::size_t>(offset) + size;
        }

        return true;
    }

    std::uint16_t ReadMessageWord(std::span<const std::uint8_t> data, std::size_t offset)
    {
        std::uint16_t value = 0;
        std::memcpy(&value, data.data() + offset, sizeof(value));
        return value;
    }

    std::size_t FindPackedTextEnd(std::span<const std::uint8_t> data, std::size_t messageStart,
        std::size_t messageEnd, std::size_t textStart, std::size_t textEnd)
    {
        std::size_t packedStart = 0;
        for (auto cursor = messageStart; cursor < messageEnd;)
        {
            if (!packedStart)
            {
                if (messageEnd - cursor < 2)
                    return 0;
                if (ReadMessageWord(data, cursor) == 0x8000)
                    packedStart = cursor + 2;
                cursor += 2;
                continue;
            }

            if (data[cursor++] != 0xff)
                continue;
            if (cursor == messageEnd)
                return 0;
            const auto command = data[cursor++];
            if (command == 0xff || command == 0)
            {
                if (textStart >= packedStart && textEnd <= cursor - 2)
                    return cursor;
                cursor += cursor % 2;
                packedStart = 0;
            }
        }
        return 0;
    }

    bool ExpandPackedMessage(std::vector<std::uint8_t>& bytes, std::vector<ArchiveRecord>& records,
        std::size_t recordIndex, const std::vector<std::uint8_t>& find, const std::vector<std::uint8_t>& replacement)
    {
        if (recordIndex >= records.size() || find.empty() || replacement.size() <= find.size())
            return false;

        auto& record = records[recordIndex];
        const auto data = std::span<const std::uint8_t>(bytes).subspan(record.dataOffset, record.size);
        if (data.size() < 2 || data.size() % 2 != 0)
            return false;

        // A MES record begins with a count and a table of 16-bit word offsets.
        const auto pointerTableEnd = (static_cast<std::size_t>(ReadMessageWord(data, 0)) + 1) * 2;
        if (pointerTableEnd > data.size())
            return false;
        const auto match = std::search(data.begin() + pointerTableEnd, data.end(), find.begin(), find.end());
        if (match == data.end() || std::search(match + 1, data.end(), find.begin(), find.end()) != data.end())
            return false;

        const auto textStart = static_cast<std::size_t>(match - data.begin());
        const auto textEnd = textStart + find.size();
        std::size_t messageStart = 0;
        std::size_t messageEnd = data.size();
        std::size_t lastMessageOffset = 0;
        for (std::size_t field = 2; field < pointerTableEnd; field += 2)
        {
            const auto offset = static_cast<std::size_t>(ReadMessageWord(data, field)) * 2;
            if (offset < pointerTableEnd || offset > data.size())
                return false;
            lastMessageOffset = (std::max)(lastMessageOffset, offset);
            if (offset <= textStart)
                messageStart = (std::max)(messageStart, offset);
            else
                messageEnd = (std::min)(messageEnd, offset);
        }
        if (!messageStart || textEnd > messageEnd)
            return false;

        const auto packedEnd = FindPackedTextEnd(data, messageStart, messageEnd, textStart, textEnd);
        const auto alignedEnd = packedEnd + packedEnd % 2;
        if (!packedEnd || alignedEnd > messageEnd)
            return false;

        // The packed text terminator returns to 16-bit decoding at the next even offset.
        const auto textGrowth = replacement.size() - find.size();
        const auto newPackedEnd = packedEnd + textGrowth;
        const auto messageGrowth = newPackedEnd + newPackedEnd % 2 - alignedEnd;
        constexpr std::size_t maxMessageOffset = static_cast<std::size_t>(UINT16_MAX) * 2;
        if (record.size + messageGrowth > maxMessageOffset + 2 ||
            (lastMessageOffset >= messageEnd && lastMessageOffset + messageGrowth > maxMessageOffset))
            return false;

        // Preserve the alignment of subsequent ARC records by padding outside this MES.
        constexpr std::size_t archiveAlignment = 16;
        const auto archiveGrowth = (messageGrowth + archiveAlignment - 1) / archiveAlignment * archiveAlignment;
        if (bytes.size() > UINT32_MAX - archiveGrowth)
            return false;

        std::vector<std::uint8_t> editedText = replacement;
        editedText.insert(editedText.end(), data.begin() + textEnd, data.begin() + packedEnd);
        if (newPackedEnd % 2 != 0)
            editedText.push_back(packedEnd % 2 != 0 ? data[packedEnd] : 0);

        const auto absoluteTextStart = record.dataOffset + textStart;
        bytes.erase(bytes.begin() + absoluteTextStart, bytes.begin() + record.dataOffset + alignedEnd);
        bytes.insert(bytes.begin() + absoluteTextStart, editedText.begin(), editedText.end());

        for (std::size_t field = 2; field < pointerTableEnd; field += 2)
        {
            const auto pointer = record.dataOffset + field;
            const auto offset = ReadMessageWord(bytes, pointer);
            if (static_cast<std::size_t>(offset) * 2 >= messageEnd)
            {
                const auto shifted = static_cast<std::uint16_t>(offset + messageGrowth / 2);
                std::memcpy(bytes.data() + pointer, &shifted, sizeof(shifted));
            }
        }

        record.size += messageGrowth;
        WriteU32(bytes, record.headerOffset + 8, static_cast<std::uint32_t>(record.size));
        WriteU32(bytes, record.headerOffset + 12, static_cast<std::uint32_t>(record.size));
        bytes.insert(bytes.begin() + record.dataOffset + record.size, archiveGrowth - messageGrowth, 0);
        for (std::size_t index = recordIndex + 1; index < records.size(); ++index)
        {
            auto& subsequent = records[index];
            subsequent.dataOffset += archiveGrowth;
            WriteU32(bytes, subsequent.headerOffset, static_cast<std::uint32_t>(subsequent.dataOffset));
        }

        return true;
    }

    bool ReplaceByteAt(std::vector<std::uint8_t>& bytes, const ArchiveRecord& record, std::size_t offset,
        std::uint8_t expected, std::uint8_t replacement)
    {
        if (offset >= record.size || bytes[record.dataOffset + offset] != expected)
            return false;
        bytes[record.dataOffset + offset] = replacement;
        return true;
    }

    bool EndsWithMsgArchive(std::wstring path)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        constexpr wchar_t suffix[] = L"\\data\\msg.arc";
        constexpr std::size_t suffixLength = (sizeof(suffix) / sizeof(suffix[0])) - 1;
        if (path.size() == suffixLength - 1 && path == L"data\\msg.arc")
            return true;
        return path.size() >= suffixLength && path.compare(path.size() - suffixLength, suffixLength, suffix) == 0;
    }

    bool EndsWithMsgArchive(const char* path)
    {
        if (!path)
            return false;
        std::string normalized(path);
        std::replace(normalized.begin(), normalized.end(), '/', '\\');
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        constexpr char suffix[] = "\\data\\msg.arc";
        constexpr std::size_t suffixLength = sizeof(suffix) - 1;
        if (normalized == "data\\msg.arc")
            return true;
        return normalized.size() >= suffixLength && normalized.compare(normalized.size() - suffixLength, suffixLength, suffix) == 0;
    }

    bool EndsWithSuffix(std::wstring path, std::wstring suffix)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        std::replace(suffix.begin(), suffix.end(), L'/', L'\\');
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        while (!suffix.empty() && suffix.front() == L'\\')
            suffix.erase(suffix.begin());
        return path == suffix || (path.size() > suffix.size() && path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0 && path[path.size() - suffix.size() - 1] == L'\\');
    }

    bool EndsWithSuffix(std::string path, std::string suffix)
    {
        std::replace(path.begin(), path.end(), '/', '\\');
        std::replace(suffix.begin(), suffix.end(), '/', '\\');
        std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        while (!suffix.empty() && suffix.front() == '\\')
            suffix.erase(suffix.begin());
        return path == suffix || (path.size() > suffix.size() && path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0 && path[path.size() - suffix.size() - 1] == '\\');
    }

    bool IsSoundArchivePath(std::wstring path)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        const auto soundPosition = path.find(L"data\\sound\\");
        return soundPosition != std::wstring::npos && path.size() >= 4 && path.compare(path.size() - 4, 4, L".afs") == 0;
    }

    bool IsSoundArchivePath(const char* path)
    {
        if (!path)
            return false;
        std::string normalized(path);
        std::replace(normalized.begin(), normalized.end(), '/', '\\');
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto soundPosition = normalized.find("data\\sound\\");
        return soundPosition != std::string::npos && normalized.size() >= 4 && normalized.compare(normalized.size() - 4, 4, ".afs") == 0;
    }

#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
    bool IsCostumeArchivePath(std::wstring path)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return path == L"data\\arc.arc" || EndsWithSuffix(path, L"data\\arc.arc") ||
            path == L"data\\chrpl.arc" || EndsWithSuffix(path, L"data\\chrpl.arc");
    }

    bool IsCostumeArchivePath(const char* path)
    {
        if (!path)
            return false;
        std::string normalized(path);
        std::replace(normalized.begin(), normalized.end(), '/', '\\');
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return normalized == "data\\arc.arc" || EndsWithSuffix(normalized, std::string("data\\arc.arc")) ||
            normalized == "data\\chrpl.arc" || EndsWithSuffix(normalized, std::string("data\\chrpl.arc"));
    }
#endif

    const std::wstring* FindAudioRedirect(LPCWSTR fileName, std::size_t& redirectIndex)
    {
        if (!fileName)
            return nullptr;
        for (std::size_t index = 0; index < g_audioArchiveRedirectsW.size(); ++index)
        {
            const auto& redirect = g_audioArchiveRedirectsW[index];
            if (EndsWithSuffix(fileName, redirect.first))
            {
                redirectIndex = index;
                return &redirect.second;
            }
        }
        return nullptr;
    }

    const std::string* FindAudioRedirect(LPCSTR fileName, std::size_t& redirectIndex)
    {
        if (!fileName)
            return nullptr;
        for (std::size_t index = 0; index < g_audioArchiveRedirectsA.size(); ++index)
        {
            const auto& redirect = g_audioArchiveRedirectsA[index];
            if (EndsWithSuffix(fileName, redirect.first))
            {
                redirectIndex = index;
                return &redirect.second;
            }
        }
        return nullptr;
    }

#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
    const std::wstring* FindCostumeArchiveRedirect(LPCWSTR fileName, std::size_t& redirectIndex)
    {
        if (!fileName)
            return nullptr;
        for (std::size_t index = 0; index < g_costumeArchiveRedirectsW.size(); ++index)
        {
            const auto& redirect = g_costumeArchiveRedirectsW[index];
            if (EndsWithSuffix(fileName, redirect.first))
            {
                redirectIndex = index;
                return &redirect.second;
            }
        }
        return nullptr;
    }

    const std::string* FindCostumeArchiveRedirect(LPCSTR fileName, std::size_t& redirectIndex)
    {
        if (!fileName)
            return nullptr;
        for (std::size_t index = 0; index < g_costumeArchiveRedirectsA.size(); ++index)
        {
            const auto& redirect = g_costumeArchiveRedirectsA[index];
            if (EndsWithSuffix(fileName, redirect.first))
            {
                redirectIndex = index;
                return &redirect.second;
            }
        }
        return nullptr;
    }
#endif

    void LogAudioArchiveOpenedOnce(std::size_t redirectIndex)
    {
        std::lock_guard<std::mutex> lock(g_audioArchiveRedirectLogMutex);
        if (redirectIndex >= g_audioArchiveRedirectLogged.size() || redirectIndex >= g_audioArchiveRedirectsA.size() ||
            g_audioArchiveRedirectLogged[redirectIndex])
            return;
        g_audioArchiveRedirectLogged[redirectIndex] = true;
        sh3e::log::Write("INFO", "[Audio Enhancement Pack] Opened replacement archive " + g_audioArchiveRedirectsA[redirectIndex].first + ".");
    }

#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
    void LogCostumeArchiveOpenedOnce(std::size_t redirectIndex)
    {
        std::lock_guard<std::mutex> lock(g_audioArchiveRedirectLogMutex);
        if (redirectIndex >= g_costumeArchiveRedirectLogged.size() || redirectIndex >= g_costumeArchiveRedirectsA.size() ||
            g_costumeArchiveRedirectLogged[redirectIndex])
            return;
        g_costumeArchiveRedirectLogged[redirectIndex] = true;
        sh3e::log::Write("INFO", "[PS2 costumes] Opened prepared archive " + g_costumeArchiveRedirectsA[redirectIndex].first + ".");
    }
#endif

    HANDLE WINAPI RedirectedCreateFileA(LPCSTR fileName, DWORD desiredAccess, DWORD shareMode,
        LPSECURITY_ATTRIBUTES securityAttributes, DWORD creationDisposition, DWORD flagsAndAttributes, HANDLE templateFile)
    {
        if (fileName && (EndsWithMsgArchive(fileName) || IsSoundArchivePath(fileName)
#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
            || IsCostumeArchivePath(fileName)
#endif
            ))
        {
            const bool archivesReady = WaitForContentArchiveReady();
            if (archivesReady)
            {
            if (!g_overrideArchivePathA.empty() && g_originalCreateFileA)
            {
                if (EndsWithMsgArchive(fileName))
                    return g_originalCreateFileA(g_overrideArchivePathA.c_str(), desiredAccess, shareMode,
                        securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
            }
            std::size_t redirectIndex = 0;
            if (const auto* replacementPath = FindAudioRedirect(fileName, redirectIndex); replacementPath && g_originalCreateFileA)
            {
                const bool traceFirstOpen = InterlockedCompareExchange(&g_firstAudioArchiveOpenTraceStarted, 1, 0) == 0;
                const auto openStart = GetTickCount64();
                if (traceFirstOpen)
                    sh3e::log::Write("INFO", "[Audio Enhancement Pack] Starting first replacement archive open.");
                const auto handle = g_originalCreateFileA(replacementPath->c_str(), desiredAccess, shareMode,
                    securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
                if (traceFirstOpen)
                    sh3e::log::Write("INFO", "[Audio Enhancement Pack] First replacement archive open returned after " +
                        std::to_string(GetTickCount64() - openStart) + " ms.");
                if (handle != INVALID_HANDLE_VALUE)
                    LogAudioArchiveOpenedOnce(redirectIndex);
                return handle;
            }
#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
            if (const auto* replacementPath = FindCostumeArchiveRedirect(fileName, redirectIndex); replacementPath && g_originalCreateFileA)
            {
                const auto handle = g_originalCreateFileA(replacementPath->c_str(), desiredAccess, shareMode,
                    securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
                if (handle != INVALID_HANDLE_VALUE)
                    LogCostumeArchiveOpenedOnce(redirectIndex);
                return handle;
            }
#endif
            }
        }

        return g_originalCreateFileA
            ? g_originalCreateFileA(fileName, desiredAccess, shareMode, securityAttributes, creationDisposition, flagsAndAttributes, templateFile)
            : INVALID_HANDLE_VALUE;
    }

    HANDLE WINAPI RedirectedCreateFileW(LPCWSTR fileName, DWORD desiredAccess, DWORD shareMode,
        LPSECURITY_ATTRIBUTES securityAttributes, DWORD creationDisposition, DWORD flagsAndAttributes, HANDLE templateFile)
    {
        if (fileName && (EndsWithMsgArchive(fileName) || IsSoundArchivePath(fileName)
#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
            || IsCostumeArchivePath(fileName)
#endif
            ))
        {
            const bool archivesReady = WaitForContentArchiveReady();
            if (archivesReady)
            {
            if (EndsWithMsgArchive(fileName) && !g_overrideArchivePath.empty() && g_originalCreateFileW)
                return g_originalCreateFileW(g_overrideArchivePath.c_str(), desiredAccess, shareMode,
                    securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
            std::size_t redirectIndex = 0;
            if (const auto* replacementPath = FindAudioRedirect(fileName, redirectIndex); replacementPath && g_originalCreateFileW)
            {
                const bool traceFirstOpen = InterlockedCompareExchange(&g_firstAudioArchiveOpenTraceStarted, 1, 0) == 0;
                const auto openStart = GetTickCount64();
                if (traceFirstOpen)
                    sh3e::log::Write("INFO", "[Audio Enhancement Pack] Starting first replacement archive open.");
                const auto handle = g_originalCreateFileW(replacementPath->c_str(), desiredAccess, shareMode,
                    securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
                if (traceFirstOpen)
                    sh3e::log::Write("INFO", "[Audio Enhancement Pack] First replacement archive open returned after " +
                        std::to_string(GetTickCount64() - openStart) + " ms.");
                if (handle != INVALID_HANDLE_VALUE)
                    LogAudioArchiveOpenedOnce(redirectIndex);
                return handle;
            }
#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
            if (const auto* replacementPath = FindCostumeArchiveRedirect(fileName, redirectIndex); replacementPath && g_originalCreateFileW)
            {
                const auto handle = g_originalCreateFileW(replacementPath->c_str(), desiredAccess, shareMode,
                    securityAttributes, creationDisposition, flagsAndAttributes, templateFile);
                if (handle != INVALID_HANDLE_VALUE)
                    LogCostumeArchiveOpenedOnce(redirectIndex);
                return handle;
            }
#endif
            }
        }

        return g_originalCreateFileW
            ? g_originalCreateFileW(fileName, desiredAccess, shareMode, securityAttributes, creationDisposition, flagsAndAttributes, templateFile)
            : INVALID_HANDLE_VALUE;
    }

    bool ReplaceImportThunk(DWORD* thunk, DWORD replacement, DWORD& original)
    {
        DWORD oldProtection = 0;
        if (!VirtualProtect(thunk, sizeof(*thunk), PAGE_READWRITE, &oldProtection))
            return false;

        original = *thunk;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(thunk), static_cast<LONG>(replacement));

        DWORD ignored = 0;
        VirtualProtect(thunk, sizeof(*thunk), oldProtection, &ignored);
        return true;
    }

    bool InstallFileOpenRedirect(HMODULE executable)
    {
        auto* base = reinterpret_cast<std::uint8_t*>(executable);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0)
            return false;

        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
            nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
            return false;

        const auto& importDirectory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (importDirectory.VirtualAddress == 0 || importDirectory.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR))
            return false;

        bool hookedA = false;
        bool hookedW = false;
        auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + importDirectory.VirtualAddress);

        for (; descriptor->Name != 0; ++descriptor)
        {
            if (descriptor->OriginalFirstThunk == 0 || descriptor->FirstThunk == 0)
                continue;

            auto* names = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + descriptor->OriginalFirstThunk);
            auto* addressTable = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + descriptor->FirstThunk);

            for (; names->u1.AddressOfData != 0; ++names, ++addressTable)
            {
                if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal))
                    continue;
                const auto* import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
                const auto* functionName = reinterpret_cast<const char*>(import->Name);

                if (std::strcmp(functionName, "CreateFileA") == 0)
                {
                    DWORD original = 0;
                    auto* slot = reinterpret_cast<DWORD*>(&addressTable->u1.Function);
                    g_originalCreateFileA = reinterpret_cast<CreateFileAFunction>(static_cast<std::uintptr_t>(*slot));
                    const auto replacement = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(&RedirectedCreateFileA));
                    if (ReplaceImportThunk(slot, replacement, original))
                    {
                        g_originalCreateFileA = reinterpret_cast<CreateFileAFunction>(static_cast<std::uintptr_t>(original));
                        hookedA = true;
                    }
                    else
                    {
                        g_originalCreateFileA = nullptr;
                    }
                }
                else if (std::strcmp(functionName, "CreateFileW") == 0)
                {
                    DWORD original = 0;
                    auto* slot = reinterpret_cast<DWORD*>(&addressTable->u1.Function);
                    g_originalCreateFileW = reinterpret_cast<CreateFileWFunction>(static_cast<std::uintptr_t>(*slot));
                    const auto replacement = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(&RedirectedCreateFileW));
                    if (ReplaceImportThunk(slot, replacement, original))
                    {
                        g_originalCreateFileW = reinterpret_cast<CreateFileWFunction>(static_cast<std::uintptr_t>(original));
                        hookedW = true;
                    }
                    else
                    {
                        g_originalCreateFileW = nullptr;
                    }
                }
            }
        }

        return hookedA || hookedW;
    }

    bool LoadFile(const std::wstring& path, std::vector<std::uint8_t>& bytes)
    {
        const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        LARGE_INTEGER fileSize{};
        if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart <= 0 ||
            fileSize.QuadPart > static_cast<LONGLONG>((std::numeric_limits<DWORD>::max)()))
        {
            CloseHandle(file);
            return false;
        }

        bytes.resize(static_cast<std::size_t>(fileSize.QuadPart));
        DWORD bytesRead = 0;
        const bool loaded = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &bytesRead, nullptr) != FALSE && static_cast<std::size_t>(bytesRead) == bytes.size();
        CloseHandle(file);
        return loaded;
    }

    bool SaveFile(const std::wstring& path, const std::vector<std::uint8_t>& bytes)
    {
        const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        DWORD bytesWritten = 0;
        const bool saved = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &bytesWritten, nullptr) != FALSE && static_cast<std::size_t>(bytesWritten) == bytes.size() && FlushFileBuffers(file) != FALSE;
        CloseHandle(file);
        return saved;
    }

    bool PatchMessageArchive(std::vector<std::uint8_t>& bytes, bool fixWishHouse, bool fixEnglishTypos,
        bool restoreMissingSewerText, std::uint32_t& referenceCount, std::uint32_t& typoFixCount, std::uint32_t& sewerFixCount)
    {
        referenceCount = 0;
        typoFixCount = 0;
        sewerFixCount = 0;
        std::vector<ArchiveRecord> records;
        if (!ReadArchiveRecords(bytes, records))
            return false;

        if (fixWishHouse)
        {
            for (const auto& record : records)
            {
                auto position = record.dataOffset;
                const auto end = position + record.size;
                while (position + sizeof(kWishHouseName) <= end)
                {
                    if (std::memcmp(bytes.data() + position, kWishHouseName, sizeof(kWishHouseName)) == 0)
                    {
                        std::memcpy(bytes.data() + position, kWishHouseReplacement, sizeof(kWishHouseReplacement));
                        ++referenceCount;
                        position += sizeof(kWishHouseName);
                    }
                    else
                    {
                        ++position;
                    }
                }
            }

            if (referenceCount != kExpectedWishHouseReferences)
                return false;
        }

        if (fixEnglishTypos)
        {
            // These are the English archive records containing the affected messages.
            if (!ReplaceByteAt(bytes, records[6], 0x1edf, 'E', 'Y')) // "makes me head hurt" -> "makes my head hurt"
                return false;

            const std::vector<std::uint8_t> apartmentSign = {
                'A','P','A','R','T','M','E','N','T',0,'I','S',0,'N','E','A','R'
            };
            const std::vector<std::uint8_t> apartmentSignFixed = {
                'A','P','A','R','T','M','E','N','T','S',0,'I','S',0,'N','E','A','R'
            };
            if (!ExpandPackedMessage(bytes, records, 80, apartmentSign, apartmentSignFixed))
                return false;

            // The memoir line uses the game font's special S glyph for this letter.
            if (!ReplaceByteAt(bytes, records[44], 0x1176, 'S', '3'))
                return false;

            const std::vector<std::uint8_t> subwayText = {
                '4','H','E','R','E',0,'A','R','E',0,'S','T','E','P','L','A','D','D','E','R',0,
                'A','N','D',0xff,0xfd,'W','H','E','E','L','B','A','R','R','O','W','S',0,'B','L','O','C','K','I','N','G',0,
                'T','H','E',0,'W','A','Y'
            };
            const std::vector<std::uint8_t> subwayTextFixed = {
                '4','H','E','R','E',0,'I','S',0,'A',0,'S','T','E','P',0,'L','A','D','D','E','R',0,
                0x0c,0,'A',0,'W','H','E','E','L','B','A','R','R','O','W',0xff,0xfd,'A','N','D',0,
                'O','T','H','E','R',0,'S','T','U','F','F',0,
                'B','L','O','C','K','I','N','G',0,'T','H','E',0,'W','A','Y'
            };

            if (!ExpandPackedMessage(bytes, records, 76, subwayText, subwayTextFixed))
                return false;

            typoFixCount = 4;
        }

        if (restoreMissingSewerText)
        {
            if (records.size() <= 72 || records[72].size < 0xb20)
                return false;

            std::memcpy(bytes.data() + records[72].dataOffset + 0xab0, kSewerFirstLine, sizeof(kSewerFirstLine));
            std::memcpy(bytes.data() + records[72].dataOffset + 0xae8, kSewerSecondLine, sizeof(kSewerSecondLine));
            // The original patch reserves fixed-width text slots (0x31 and 0x23 bytes).
            std::fill(bytes.begin() + records[72].dataOffset + 0xab0 + sizeof(kSewerFirstLine), bytes.begin() + records[72].dataOffset + 0xab0 + 0x31, 0);
            std::fill(bytes.begin() + records[72].dataOffset + 0xae8 + sizeof(kSewerSecondLine), bytes.begin() + records[72].dataOffset + 0xae8 + 0x23, 0);
            sewerFixCount = 1;
        }

        return true;
    }

    // SH3 opens files with CreateFileA, which only understands the system ANSI
    // code page. Convert a path for those calls, failing instead of silently
    // turning unsupported characters (e.g. in a Cyrillic user name) into '?'.
    bool ConvertToAnsi(const std::wstring& path, std::string& result)
    {
        const bool utf8CodePage = GetACP() == CP_UTF8; // Any path converts; no lossy check allowed.
        const DWORD flags = utf8CodePage ? 0 : WC_NO_BEST_FIT_CHARS;
        BOOL lossy = FALSE;
        const auto length = WideCharToMultiByte(CP_ACP, flags, path.c_str(), -1, nullptr, 0, nullptr,
            utf8CodePage ? nullptr : &lossy);
        if (length <= 0 || lossy)
            return false;

        std::string converted(static_cast<std::size_t>(length), '\0');
        if (WideCharToMultiByte(CP_ACP, flags, path.c_str(), -1, converted.data(), length, nullptr,
                utf8CodePage ? nullptr : &lossy) == 0 || lossy)
            return false;

        converted.pop_back();
        result = std::move(converted);
        return true;
    }

    // As above, but fall back to the 8.3 short path (e.g. C:\Users\ALEKSE~1),
    // which is plain ASCII when short names are enabled. The file must exist.
    bool ToAnsiPath(const std::wstring& path, std::string& result)
    {
        if (ConvertToAnsi(path, result))
            return true;

        const auto required = GetShortPathNameW(path.c_str(), nullptr, 0);
        if (required == 0)
            return false;
        std::wstring shortPath(required, L'\0');
        const auto written = GetShortPathNameW(path.c_str(), shortPath.data(), required);
        if (written == 0 || written >= required)
            return false;
        shortPath.resize(written);
        return ConvertToAnsi(shortPath, result);
    }

    // True when the process that owned a temp folder may still be using it.
    bool SidecarOwnerIsRunning(DWORD processId)
    {
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
        if (!process)
        {
            // No such process, or one this user cannot query (a service that
            // reused the ID). %TEMP% is per user, so the game that made the
            // folder can always be queried. Other failures keep the folder.
            const auto error = GetLastError();
            return error != ERROR_INVALID_PARAMETER && error != ERROR_ACCESS_DENIED;
        }

        DWORD exitCode = 0;
        bool running = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
        if (running)
        {
            // A reused process ID only counts if it belongs to the same game executable.
            wchar_t ownerPath[MAX_PATH]{};
            wchar_t ownPath[MAX_PATH]{};
            DWORD ownerLength = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, ownerPath, &ownerLength) &&
                GetModuleFileNameW(nullptr, ownPath, MAX_PATH) != 0)
            {
                const auto* ownerName = std::wcsrchr(ownerPath, L'\\');
                const auto* ownName = std::wcsrchr(ownPath, L'\\');
                running = _wcsicmp(ownerName ? ownerName + 1 : ownerPath, ownName ? ownName + 1 : ownPath) == 0;
            }
        }

        CloseHandle(process);
        return running;
    }

    // Each launch writes msg.arc to %TEMP%\SH3Enhanced_<pid>. Remove folders
    // left by earlier launches whose game process has exited.
    void RemoveStaleSidecarFolders(const std::wstring& tempRoot)
    {
        constexpr wchar_t prefix[] = L"SH3Enhanced_";
        constexpr std::size_t prefixLength = std::size(prefix) - 1;

        WIN32_FIND_DATAW folder{};
        const auto search = FindFirstFileW((tempRoot + prefix + L"*").c_str(), &folder);
        if (search == INVALID_HANDLE_VALUE)
            return;

        std::size_t removed = 0;
        do
        {
            if ((folder.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
                (folder.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                continue;

            const std::wstring name = folder.cFileName;
            const auto idText = name.substr(prefixLength);
            if (idText.empty() || idText.size() > 10 ||
                !std::all_of(idText.begin(), idText.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
                continue;

            const auto processId = static_cast<DWORD>(std::wcstoul(idText.c_str(), nullptr, 10));
            if (processId == GetCurrentProcessId() || SidecarOwnerIsRunning(processId))
                continue;

            const auto directory = tempRoot + name + L"\\";
            WIN32_FIND_DATAW file{};
            const auto files = FindFirstFileW((directory + L"*").c_str(), &file);
            if (files != INVALID_HANDLE_VALUE)
            {
                do
                {
                    if ((file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
                        DeleteFileW((directory + file.cFileName).c_str());
                } while (FindNextFileW(files, &file));
                FindClose(files);
            }

            if (RemoveDirectoryW(directory.c_str()))
                ++removed;
        } while (FindNextFileW(search, &folder));
        FindClose(search);

        if (removed != 0)
            sh3e::log::Write("INFO", "[Content] Removed " + std::to_string(removed) +
                " temporary message-archive folder(s) left by earlier launches.");
    }

    bool CreateSidecar(const std::wstring& gameDirectory, bool fixWishHouse, bool fixEnglishTypos,
        bool restoreMissingSewerText, std::wstring& sidecarPath, std::uint32_t& referenceCount,
        std::uint32_t& typoFixCount, std::uint32_t& sewerFixCount)
    {
        const auto sourcePath = gameDirectory + L"\\data\\msg.arc";
        std::vector<std::uint8_t> bytes;
        if (!LoadFile(sourcePath, bytes))
        {
            sh3e::log::Write("WARN", "[Content] Could not read data\\msg.arc.");
            return false;
        }

        if (!PatchMessageArchive(bytes, fixWishHouse, fixEnglishTypos, restoreMissingSewerText,
            referenceCount, typoFixCount, sewerFixCount))
        {
            sh3e::log::Write("WARN", "[Content] msg.arc did not match the expected English message layout.");
            return false;
        }

        wchar_t tempPath[MAX_PATH]{};
        const auto tempLength = GetTempPathW(MAX_PATH, tempPath);
        if (tempLength == 0 || tempLength >= MAX_PATH)
            return false;

        RemoveStaleSidecarFolders(std::wstring(tempPath, tempLength));

        std::wstring directory(tempPath, tempLength);
        directory += L"SH3Enhanced_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
        if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;

        sidecarPath = directory + L"msg.arc";
        if (!SaveFile(sidecarPath, bytes))
        {
            DeleteFileW(sidecarPath.c_str());
            return false;
        }

        if (!ToAnsiPath(sidecarPath, g_overrideArchivePathA))
        {
            sh3e::log::Write("WARN", "[Content] The temp folder path contains characters the game cannot open; "
                "text fixes are skipped and the original data\\msg.arc is used.");
            DeleteFileW(sidecarPath.c_str());
            sidecarPath.clear();
            g_overrideArchivePathA.clear();
            return false;
        }

        std::string unused;
        if (!ConvertToAnsi(sidecarPath, unused))
            sh3e::log::Write("INFO", "[Content] Using the short temp path for the message archive: " + g_overrideArchivePathA);
        return true;
    }

    // Builds the ANSI redirect list used by the CreateFileA hook. Entries whose
    // path cannot be expressed in the ANSI code page are skipped with a warning
    // so the game falls back to its original archive instead of crashing.
    std::vector<std::pair<std::string, std::string>> ToAnsiRedirects(
        const std::vector<std::pair<std::wstring, std::wstring>>& redirects, const char* logPrefix)
    {
        std::vector<std::pair<std::string, std::string>> result;
        for (const auto& redirect : redirects)
        {
            std::string suffix;
            std::string path;
            if (!ConvertToAnsi(redirect.first, suffix) || !ToAnsiPath(redirect.second, path))
            {
                sh3e::log::Write("WARN", std::string(logPrefix) + " A replacement archive path contains characters "
                    "the game cannot open; the original archive is used instead.");
                continue;
            }
            result.emplace_back(std::move(suffix), std::move(path));
        }
        return result;
    }
}

bool InstallContentFileRedirectHooks(HMODULE executable)
{
    InterlockedExchange(&g_archiveRedirectWaitTimedOut, 0);
    if (!g_archiveReadyEvent)
        g_archiveReadyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    if (!g_archiveReadyEvent)
        return false;

    g_fileOpenHooksInstalled = InstallFileOpenRedirect(executable);
    if (!g_fileOpenHooksInstalled)
        SetEvent(g_archiveReadyEvent);

    return g_fileOpenHooksInstalled;
}

void SetAudioArchiveRedirects(const std::vector<std::pair<std::wstring, std::wstring>>& redirects)
{
    InterlockedExchange(&g_firstAudioArchiveOpenTraceStarted, 0);
    g_audioArchiveRedirectsW = redirects;
    g_audioArchiveRedirectLogged.assign(redirects.size(), false);
    g_audioArchiveRedirectsA = ToAnsiRedirects(redirects, "[Audio Enhancement Pack]");
}

#if !defined(SH3E_DISABLE_PS2_COSTUMES) && !defined(SH3E_DISABLE_PS2_COSTUME_MODELS)
void SetCostumeArchiveRedirects(const std::vector<std::pair<std::wstring, std::wstring>>& redirects)
{
    g_costumeArchiveRedirectsW = redirects;
    g_costumeArchiveRedirectLogged.assign(redirects.size(), false);
    g_costumeArchiveRedirectsA = ToAnsiRedirects(redirects, "[PS2 costumes]");
}
#endif

void SignalContentArchiveReady()
{
    if (g_archiveReadyEvent)
    {
        if (SetEvent(g_archiveReadyEvent))
            sh3e::log::Write("INFO", "[Content] Archive redirect setup is ready.");
        else
            sh3e::log::Write("WARN", "[Content] Could not signal archive redirect readiness; original archives will be used after the short wait.");
    }
}

bool InstallContentTextPatches(const std::wstring& gameDirectory, const Config& config)
{
    if (!g_fileOpenHooksInstalled)
    {
        sh3e::log::Write("ERROR", "[Content] Message archive file-open hooks were not installed.");
        return false;
    }

    std::uint32_t referenceCount = 0;
    std::uint32_t typoFixCount = 0;
    std::uint32_t sewerFixCount = 0;

    if (!CreateSidecar(gameDirectory, config.fixWishHouse, config.fixEnglishTypos, config.restoreMissingSewerText, g_overrideArchivePath, referenceCount, typoFixCount, sewerFixCount))
        return false;

    if (config.fixWishHouse)
        sh3e::log::Write("INFO", "[Content] Wish House name corrected in " + std::to_string(referenceCount) + " references.");

    if (config.fixEnglishTypos)
        sh3e::log::Write("INFO", "[Content] English typo fixes installed (" + std::to_string(typoFixCount) + " corrections).");

    if (config.restoreMissingSewerText)
        sh3e::log::Write("INFO", "[Content] Missing sewer text restored in " + std::to_string(sewerFixCount) + " message entry.");

    sh3e::log::Write("INFO", "[Content] Temporary message archive prepared; the installed data\\msg.arc was left unchanged.");
    return true;
}
}
