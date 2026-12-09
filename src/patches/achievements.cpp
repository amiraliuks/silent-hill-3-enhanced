#include "patches.h"
#include "patch_utils.h"
#include "../achievement_popup.h"
#include "../game_state.h"
#include "../logger.h"
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

// Achievements based on the Silent Hill 3 list from Silent Hill HD Collection.
// A worker thread watches the game's own counters and inventory, saves progress,
// builds each popup image and plays the unlock sound. The game's render thread
// only uploads the finished image and draws it in Present.
namespace sh3e::patches
{
namespace
{
    struct Achievement
    {
        const wchar_t* key;          // progress key and icon file name
        const wchar_t* name;
        const wchar_t* description;
    };

    // Same order as the HD Collection list.
    constexpr std::array<Achievement, 22> kAchievements{{
        { L"roll-the-credits", L"I Guess it's Time to Roll the Credits", L"Unlock all achievements in SH3." },
        { L"normal-ending", L"I'm Normal I Promise", L"Unlock the \"Normal\" ending." },
        { L"possessed-ending", L"It Was All in Your Head", L"Unlock the \"Possessed\" ending." },
        { L"ufo-ending", L"Coolest. Dad. Ever.", L"Unlock the \"UFO\" ending." },
        { L"adrenaline-junkie", L"Adrenaline Junkie", L"Complete SH3 in 3 hours or less." },
        { L"wall-basher", L"Wall Basher", L"Acquire the Silencer." },
        { L"new-sheriff", L"There's a New Sheriff in Town", L"Acquire the Beam Saber." },
        { L"flame-on", L"Flame On", L"Acquire the Flamethrower." },
        { L"what-the-hill", L"What the Hill Just Happened?", L"Acquire the Gold and Silver pipes." },
        { L"makes-my-head-hurt", L"Makes My Head Hurt", L"Complete SH3 with 2 saves or less." },
        { L"if-looks-could-kill", L"If Looks Could Kill", L"Unlock the Heather Beam." },
        { L"wheres-luna", L"Where's Luna?", L"Equip the \"Princess Heart\" costume." },
        { L"heathers-got-a-gun", L"Heather's Got a Gun", L"Acquire the Unlimited Submachine Gun." },
        { L"pest-control", L"Pest Control", L"Defeat Split Worm in under 2 minutes." },
        { L"eye-for-an-eye", L"Eye For an Eye", L"Defeat Missionary in under 2 minutes." },
        { L"a-time-to-kill", L"A Time to Kill", L"Defeat Leonard in under 3 minutes." },
        { L"lost-memory", L"Lost Memory", L"Defeat Memory of Alessa in under 3 minutes." },
        { L"blasphemy", L"Blasphemy", L"Defeat God in under 8 minutes." },
        { L"not-an-fps", L"This Isn't an FPS!", L"Defeat at least 75 enemies by shooting in SH3." },
        { L"look-like-monsters", L"They Look like Monsters to You?", L"Defeat at least 75 enemies by fighting in SH3." },
        { L"hoarder", L"Hoarder", L"Pick up at least 100 items in SH3." },
        { L"ninja", L"Ninja", L"Receive less than 500 points of damage in one game, in SH3." },
    }};

    enum AchievementIndex : std::size_t
    {
        kRollTheCredits, kNormalEnding, kPossessedEnding, kUfoEnding, kAdrenalineJunkie,
        kWallBasher, kNewSheriff, kFlameOn, kWhatTheHill, kMakesMyHeadHurt, kIfLooksCouldKill,
        kWheresLuna, kHeathersGotAGun, kPestControl, kEyeForAnEye, kATimeToKill, kLostMemory,
        kBlasphemy, kNotAnFps, kLookLikeMonsters, kHoarder, kNinja,
    };

    // Inventory item numbers (bit positions in the game's item bitmask).
    constexpr int kItemBeamSaber = 5;
    constexpr int kItemFlamethrower = 6;
    constexpr int kItemGoldPipe = 7;
    constexpr int kItemSilverPipe = 8;
    constexpr int kItemUnlimitedSmg = 13;
    constexpr int kItemSilencer = 24;

    constexpr std::uint32_t kKillGoal = 75;
    constexpr std::uint32_t kItemGoal = 100;
    constexpr float kAdrenalineSeconds = 3.0f * 60.0f * 60.0f;
    constexpr float kNinjaDamage = 500.0f;
    constexpr std::uint8_t kCostumePrincessHeart = 3;
    constexpr std::uint16_t kUnlockHeatherBeam = 0x10;

    struct BossGoal
    {
        AchievementIndex achievement;
        float seconds;
        const char* name;
    };
    // Same order as the game's own boss timers.
    constexpr std::array<BossGoal, 5> kBossGoals{{
        { kPestControl, 120.0f, "Split Worm" },
        { kEyeForAnEye, 120.0f, "Missionary" },
        { kATimeToKill, 180.0f, "Leonard" },
        { kLostMemory, 180.0f, "Memory of Alessa" },
        { kBlasphemy, 480.0f, "God" },
    }};

    // Values the game keeps for the current playthrough.
    struct GameAddresses
    {
        const volatile std::uint16_t* saves = nullptr;
        const volatile std::uint16_t* continues = nullptr;
        const volatile std::uint16_t* items = nullptr;
        const volatile std::uint16_t* shootingKills = nullptr;
        const volatile std::uint16_t* fightingKills = nullptr;
        const volatile float* playTime = nullptr;   // seconds
        const volatile float* damage = nullptr;
        const volatile std::uint8_t* ending = nullptr; // 1 Normal, 2 Possessed, 3 UFO
        const volatile std::uint32_t* inventory = nullptr;
        // Optional: left empty if the game code does not match.
        const volatile float* bossTimes = nullptr;        // seconds spent in each boss fight
        const volatile std::uint16_t* unlocks = nullptr;  // rewards earned by completing the game
        const volatile std::uint8_t* costume = nullptr;   // costume being worn
        const volatile std::uint32_t* room = nullptr;     // room Heather is in
    };
    GameAddresses g_game;

    // Taken on the game thread when a playthrough is completed.
    struct ClearSnapshot
    {
        float playTime = 0.0f;
        float damage = 0.0f;
        std::uint16_t saves = 0;
        std::uint16_t continues = 0;
        std::uint8_t ending = 0;
        std::array<float, kBossGoals.size()> bossTimes{};
    };
    ClearSnapshot g_clear;
    volatile LONG g_clearPending = 0;
    using GameClearFunction = void(__cdecl*)();
    GameClearFunction g_originalGameClear = nullptr;

    // Worker-thread state.
    std::wstring g_progressPath;
    std::wstring g_iconDirectory;
    std::wstring g_soundPath;
    int g_soundMode = 1;
    int g_position = popup::kBottomRight;
    std::array<bool, kAchievements.size()> g_unlocked{};
    std::uint32_t g_totalShooting = 0;
    std::uint32_t g_totalFighting = 0;
    std::uint32_t g_totalItems = 0;
    IWICImagingFactory* g_imaging = nullptr;
    std::vector<std::uint8_t> g_unlockSound; // a complete WAV file in memory
    HANDLE g_toastStartedEvent = nullptr;

    // The popup image is kept in the top-left of a power-of-two texture.
    constexpr int kToastWidth = popup::kImageWidth;
    constexpr int kToastHeight = popup::kImageHeight;
    constexpr int kTextureWidth = 1024;
    constexpr int kTextureHeight = 256;
    constexpr ULONGLONG kSlideMs = 350;
    constexpr ULONGLONG kShowMs = 5500;
    constexpr ULONGLONG kFadeMs = 600;

    struct Toast
    {
        std::vector<std::uint32_t> pixels; // kToastWidth x kToastHeight, BGRA, straight alpha
    };
    std::mutex g_toastMutex;
    std::deque<std::shared_ptr<Toast>> g_toastQueue;

    // Render-thread state.
    using PresentFunction = HRESULT(WINAPI*)(void*, const RECT*, const RECT*, HWND, const RGNDATA*);
    using GetBackBufferFunction = HRESULT(WINAPI*)(void*, UINT, DWORD, void**);
    using GetRenderTargetFunction = HRESULT(WINAPI*)(void*, void**);
    using GetDescFunction = HRESULT(WINAPI*)(void*, void*);
    using ReleaseFunction = ULONG(WINAPI*)(void*);
    using CreateStateBlockFunction = HRESULT(WINAPI*)(void*, DWORD, DWORD*);
    using ApplyStateBlockFunction = HRESULT(WINAPI*)(void*, DWORD);
    using DeleteStateBlockFunction = HRESULT(WINAPI*)(void*, DWORD);
    using SetRenderStateFunction = HRESULT(WINAPI*)(void*, DWORD, DWORD);
    using SetTextureFunction = HRESULT(WINAPI*)(void*, DWORD, void*);
    using SetTextureStageStateFunction = HRESULT(WINAPI*)(void*, DWORD, DWORD, DWORD);
    using SetShaderFunction = HRESULT(WINAPI*)(void*, DWORD);
    using SceneFunction = HRESULT(WINAPI*)(void*);
    using DrawPrimitiveUPFunction = HRESULT(WINAPI*)(void*, DWORD, UINT, const void*, UINT);
    using SetViewportFunction = HRESULT(WINAPI*)(void*, const void*);
    using CreateTextureFunction = HRESULT(WINAPI*)(void*, UINT, UINT, UINT, DWORD, DWORD, DWORD, void**);
    using LockTextureRectFunction = HRESULT(WINAPI*)(void*, UINT, void*, const RECT*, DWORD);
    using UnlockTextureRectFunction = HRESULT(WINAPI*)(void*, UINT);

    struct Viewport8
    {
        DWORD x, y, width, height;
        float minZ, maxZ;
    };

    struct Vertex
    {
        float x, y, z, rhw;
        DWORD color;
        float u, v;
    };

    volatile LONG g_installed = 0;
    volatile LONG g_attachInProgress = 0;
    void* volatile g_activeDevice = nullptr;
    PresentFunction g_originalPresent = nullptr;
    void* g_hookedVtable = nullptr;
    std::shared_ptr<Toast> g_current;
    ULONGLONG g_currentStart = 0;
    bool g_currentUploaded = false;
    void* g_texture = nullptr;
    void* g_textureDevice = nullptr;
    bool g_drawFailureLogged = false;

    template <typename T>
    T VtableFunction(void* instance, std::size_t index)
    {
        return reinterpret_cast<T>((*reinterpret_cast<void***>(instance))[index]);
    }

    void Release(void* instance)
    {
        if (instance)
            VtableFunction<ReleaseFunction>(instance, 2)(instance);
    }

    std::string Narrow(const std::wstring& text)
    {
        if (text.empty())
            return {};
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    bool FileExists(const std::wstring& path)
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    // ---- Progress file ------------------------------------------------------

    std::uint32_t ReadProgress(const wchar_t* key)
    {
        return GetPrivateProfileIntW(L"Progress", key, 0, g_progressPath.c_str());
    }

    void WriteProgress(const wchar_t* key, std::uint32_t value)
    {
        WritePrivateProfileStringW(L"Progress", key, std::to_wstring(value).c_str(), g_progressPath.c_str());
    }

    void LoadProgress()
    {
        std::size_t count = 0;
        for (std::size_t i = 0; i < kAchievements.size(); ++i)
        {
            g_unlocked[i] = GetPrivateProfileIntW(L"Unlocked", kAchievements[i].key, 0, g_progressPath.c_str()) != 0;
            count += g_unlocked[i] ? 1 : 0;
        }
        g_totalShooting = ReadProgress(L"ShootingKills");
        g_totalFighting = ReadProgress(L"FightingKills");
        g_totalItems = ReadProgress(L"ItemsPickedUp");
        log::Write("INFO", "[Achievements] " + std::to_string(count) + " of " + std::to_string(kAchievements.size()) +
            " unlocked; " + std::to_string(g_totalShooting) + " shooting kills, " + std::to_string(g_totalFighting) +
            " fighting kills and " + std::to_string(g_totalItems) + " items so far.");
    }

    // ---- Popup image --------------------------------------------------------

    std::shared_ptr<Toast> ComposeToast(std::size_t index)
    {
        auto toast = std::make_shared<Toast>();
        toast->pixels = popup::Compose(g_imaging, g_iconDirectory + L"\\" + kAchievements[index].key + L".png",
            g_soundMode == 2, kAchievements[index].name, kAchievements[index].description);
        return toast->pixels.empty() ? nullptr : toast;
    }

    // ---- Sound --------------------------------------------------------------

    template <typename T>
    void SafeRelease(T*& object)
    {
        if (object)
            object->Release();
        object = nullptr;
    }

    void AppendBytes(std::vector<std::uint8_t>& out, const void* data, std::size_t size)
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    }

    // Decodes the sound (WAV or MP3) with Media Foundation into a WAV file in
    // memory, so it can be played with PlaySound from this thread.
    std::vector<std::uint8_t> DecodeSound(const std::wstring& path)
    {
        std::vector<std::uint8_t> wave;
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
            return wave;

        IMFSourceReader* reader = nullptr;
        IMFMediaType* request = nullptr;
        IMFMediaType* actual = nullptr;
        WAVEFORMATEX* format = nullptr;
        UINT32 formatSize = 0;
        std::vector<std::uint8_t> samples;
        bool finished = false;
        if (SUCCEEDED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader)) &&
            SUCCEEDED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE)) &&
            SUCCEEDED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE)) &&
            SUCCEEDED(MFCreateMediaType(&request)) &&
            SUCCEEDED(request->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) &&
            SUCCEEDED(request->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) &&
            SUCCEEDED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, request)) &&
            SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual)) &&
            SUCCEEDED(MFCreateWaveFormatExFromMFMediaType(actual, &format, &formatSize)))
        {
            for (;;)
            {
                DWORD flags = 0;
                IMFSample* sample = nullptr;
                if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample)))
                    break;
                if (sample)
                {
                    IMFMediaBuffer* buffer = nullptr;
                    BYTE* bytes = nullptr;
                    DWORD length = 0;
                    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && SUCCEEDED(buffer->Lock(&bytes, nullptr, &length)))
                    {
                        AppendBytes(samples, bytes, length);
                        buffer->Unlock();
                    }
                    SafeRelease(buffer);
                    SafeRelease(sample);
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
                {
                    finished = true;
                    break;
                }
            }
        }

        if (finished && format && !samples.empty())
        {
            const auto u32 = [&wave](std::uint32_t value) { AppendBytes(wave, &value, sizeof(value)); };
            AppendBytes(wave, "RIFF", 4);
            u32(static_cast<std::uint32_t>(4 + 8 + formatSize + 8 + samples.size()));
            AppendBytes(wave, "WAVEfmt ", 8);
            u32(formatSize);
            AppendBytes(wave, format, formatSize);
            AppendBytes(wave, "data", 4);
            u32(static_cast<std::uint32_t>(samples.size()));
            AppendBytes(wave, samples.data(), samples.size());
        }

        if (format)
            CoTaskMemFree(format);
        SafeRelease(actual);
        SafeRelease(request);
        SafeRelease(reader);
        MFShutdown();
        return wave;
    }

    void LoadUnlockSound()
    {
        if (g_soundPath.empty())
            return;
        g_unlockSound = DecodeSound(g_soundPath);
        if (g_unlockSound.empty())
            log::Write("WARN", "[Achievements] Could not decode " + Narrow(g_soundPath) + "; popups stay silent.");
        else
            log::Write("INFO", "[Achievements] Unlock sound ready (" + std::to_string(g_unlockSound.size() / 1024) + " KiB).");
    }

    void PlayUnlockSound()
    {
        if (!g_unlockSound.empty())
            PlaySoundW(reinterpret_cast<LPCWSTR>(g_unlockSound.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }

    std::wstring FindSound(const std::wstring& directory, int mode)
    {
        if (mode == 0)
            return {};
        const wchar_t* name = mode == 2 ? L"playstation3" : L"xbox360";
        for (const wchar_t* extension : { L".wav", L".mp3" })
        {
            const auto path = directory + L"\\" + name + extension;
            if (FileExists(path))
                return path;
        }
        log::Write("WARN", "[Achievements] No " + Narrow(name) + ".wav or .mp3 in the Sounds folder; popups stay silent.");
        return {};
    }

    // ---- Unlocking ----------------------------------------------------------

    void Unlock(std::size_t index)
    {
        if (g_unlocked[index])
            return;
        g_unlocked[index] = true;
        WritePrivateProfileStringW(L"Unlocked", kAchievements[index].key, L"1", g_progressPath.c_str());
        log::Write("INFO", "[Achievements] Unlocked \"" + Narrow(kAchievements[index].name) + "\".");

        if (auto toast = ComposeToast(index))
        {
            std::lock_guard lock(g_toastMutex);
            g_toastQueue.push_back(std::move(toast));
        }
        else
            log::Write("WARN", "[Achievements] Could not build the popup image.");
    }

    // Adds kills or pickups as they happen. Loading a save or starting a new
    // game changes the counter in a jump, which is not counted.
    void TrackCounter(std::uint16_t current, std::uint16_t& last, bool& seen, std::uint32_t& total, const wchar_t* key)
    {
        if (seen && current > last && current - last <= 5)
        {
            total += static_cast<std::uint32_t>(current - last);
            WriteProgress(key, total);
        }
        last = current;
        seen = true;
    }

    bool HasItem(int item)
    {
        return ((g_game.inventory[item >> 5] >> (item & 31)) & 1) != 0;
    }

    void CheckInventory()
    {
        // Log newly owned items once per launch, to confirm the item numbers.
        static std::array<std::uint32_t, 2> loggedItems{};
        for (int item = 0; item < 64; ++item)
        {
            const std::uint32_t bit = 1u << (item & 31);
            if (HasItem(item) && (loggedItems[item >> 5] & bit) == 0)
            {
                loggedItems[item >> 5] |= bit;
                log::Write("INFO", "[Achievements] Inventory has item " + std::to_string(item) + ".");
            }
        }

        if (HasItem(kItemSilencer)) Unlock(kWallBasher);
        if (HasItem(kItemBeamSaber)) Unlock(kNewSheriff);
        if (HasItem(kItemFlamethrower)) Unlock(kFlameOn);
        if (HasItem(kItemGoldPipe) && HasItem(kItemSilverPipe)) Unlock(kWhatTheHill);
        if (HasItem(kItemUnlimitedSmg)) Unlock(kHeathersGotAGun);
    }

    // Rewards and costumes: only looked at during play, once a save is loaded.
    void CheckRewards()
    {
        if (g_game.unlocks && (*g_game.unlocks & kUnlockHeatherBeam) != 0) Unlock(kIfLooksCouldKill);
        if (g_game.costume && *g_game.costume == kCostumePrincessHeart) Unlock(kWheresLuna);
    }

    void CheckBossTime(std::size_t boss, float seconds)
    {
        if (seconds > 0.0f && seconds < kBossGoals[boss].seconds)
            Unlock(kBossGoals[boss].achievement);
    }

    // The game counts the seconds of each boss fight. A fight is won once Heather
    // is in another room and play carries on; dying or loading a save moves the
    // play time back or makes it jump, which drops the fight instead.
    void TrackBosses()
    {
        static bool seen = false;
        static float lastPlayTime = 0.0f;
        static std::array<float, kBossGoals.size()> lastTimes{};
        static int fight = -1;
        static std::uint32_t fightRoom = 0;
        static float leftAt = -1.0f;

        if (!g_game.bossTimes || !g_game.room)
            return;
        const float playTime = *g_game.playTime;
        const std::uint32_t room = *g_game.room;
        std::array<float, kBossGoals.size()> times{};
        for (std::size_t i = 0; i < times.size(); ++i)
            times[i] = g_game.bossTimes[i];

        if (!seen || playTime < lastPlayTime || playTime - lastPlayTime > 5.0f)
            fight = -1;
        else
        {
            for (std::size_t i = 0; i < times.size(); ++i)
            {
                if (times[i] > lastTimes[i])
                {
                    fight = static_cast<int>(i);
                    fightRoom = room;
                    leftAt = -1.0f;
                }
            }
        }
        seen = true;
        lastPlayTime = playTime;
        lastTimes = times;

        if (fight < 0 || room == fightRoom)
            return;
        if (leftAt < 0.0f)
            leftAt = playTime;
        else if (playTime - leftAt >= 2.0f)
        {
            char line[120]{};
            sprintf_s(line, "[Achievements] %s defeated in %.1f seconds.", kBossGoals[fight].name, times[fight]);
            log::Write("INFO", line);
            CheckBossTime(static_cast<std::size_t>(fight), times[fight]);
            fight = -1;
        }
    }

    void CheckCompletedGame()
    {
        if (InterlockedExchange(&g_clearPending, 0) != 0)
        {
            const ClearSnapshot clear = g_clear;
            char line[240]{};
            sprintf_s(line, "[Achievements] Game completed: ending %u, %.0f seconds, %u saves, %u continues, %.1f damage.",
                clear.ending, clear.playTime, clear.saves, clear.continues, clear.damage);
            log::Write("INFO", line);
            if (clear.ending == 1) Unlock(kNormalEnding);
            else if (clear.ending == 2) Unlock(kPossessedEnding);
            else if (clear.ending == 3) Unlock(kUfoEnding);
            if (clear.playTime > 0.0f && clear.playTime <= kAdrenalineSeconds) Unlock(kAdrenalineJunkie);
            if (clear.saves <= 2) Unlock(kMakesMyHeadHurt);
            if (clear.damage < kNinjaDamage) Unlock(kNinja);

            if (g_game.bossTimes)
            {
                sprintf_s(line, "[Achievements] Boss times: Split Worm %.1f, Missionary %.1f, Leonard %.1f, "
                    "Memory of Alessa %.1f, God %.1f seconds.", clear.bossTimes[0], clear.bossTimes[1],
                    clear.bossTimes[2], clear.bossTimes[3], clear.bossTimes[4]);
                log::Write("INFO", line);
                for (std::size_t i = 0; i < clear.bossTimes.size(); ++i)
                    CheckBossTime(i, clear.bossTimes[i]);
            }
            // Completing the game is what hands out the Heather Beam.
            if (g_game.unlocks && (*g_game.unlocks & kUnlockHeatherBeam) != 0) Unlock(kIfLooksCouldKill);
        }
    }

    void Poll()
    {
        static std::uint16_t lastShooting = 0, lastFighting = 0, lastItems = 0;
        static bool seenShooting = false, seenFighting = false, seenItems = false;
        // The game fills in these values while it starts up and while a save
        // loads, so only changes made during play count. The first reading after
        // play resumes only sets the starting point.
        const bool playing = IsPlaying();
        if (playing)
        {
            TrackCounter(*g_game.shootingKills, lastShooting, seenShooting, g_totalShooting, L"ShootingKills");
            TrackCounter(*g_game.fightingKills, lastFighting, seenFighting, g_totalFighting, L"FightingKills");
            TrackCounter(*g_game.items, lastItems, seenItems, g_totalItems, L"ItemsPickedUp");
        }
        else
            seenShooting = seenFighting = seenItems = false;
        if (g_totalShooting >= kKillGoal) Unlock(kNotAnFps);
        if (g_totalFighting >= kKillGoal) Unlock(kLookLikeMonsters);
        if (g_totalItems >= kItemGoal) Unlock(kHoarder);
        if (playing)
        {
            CheckInventory();
            CheckRewards();
        }
        TrackBosses();
        CheckCompletedGame();

        bool everyOther = true;
        for (std::size_t i = 1; i < kAchievements.size(); ++i)
            everyOther = everyOther && g_unlocked[i];
        if (everyOther) Unlock(kRollTheCredits);
    }

    DWORD WINAPI AchievementWorker(void*)
    {
        const bool comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (!comReady || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&g_imaging))))
            log::Write("WARN", "[Achievements] Windows Imaging Component is unavailable; popups use plain icons.");

        LoadProgress();
        LoadUnlockSound();
        for (;;)
        {
            if (WaitForSingleObject(g_toastStartedEvent, 250) == WAIT_OBJECT_0)
                PlayUnlockSound();
            Poll();
        }
    }

    void __cdecl GameClearHook()
    {
        ClearSnapshot snapshot;
        snapshot.playTime = *g_game.playTime;
        snapshot.damage = *g_game.damage;
        snapshot.saves = *g_game.saves;
        snapshot.continues = *g_game.continues;
        snapshot.ending = *g_game.ending;
        if (g_game.bossTimes)
            for (std::size_t i = 0; i < snapshot.bossTimes.size(); ++i)
                snapshot.bossTimes[i] = g_game.bossTimes[i];
        g_clear = snapshot;
        // Runs first, since it hands out the rewards for completing the game.
        g_originalGameClear();
        InterlockedExchange(&g_clearPending, 1);
    }

    // ---- Drawing (render thread) --------------------------------------------

    bool EnsureTexture(void* device)
    {
        if (g_texture && g_textureDevice == device)
            return true;
        Release(g_texture);
        g_texture = nullptr;
        g_textureDevice = nullptr;
        g_currentUploaded = false;

        // A8R8G8B8 in the managed pool, so it survives a device reset.
        if (FAILED(VtableFunction<CreateTextureFunction>(device, 20)(device, kTextureWidth, kTextureHeight, 1, 0, 21, 1, &g_texture)) || !g_texture)
        {
            g_texture = nullptr;
            return false;
        }
        g_textureDevice = device;
        return true;
    }

    bool Upload(const Toast& toast)
    {
        struct LockedRect { INT pitch; void* bits; } locked{};
        if (FAILED(VtableFunction<LockTextureRectFunction>(g_texture, 16)(g_texture, 0, &locked, nullptr, 0)) || !locked.bits)
            return false;
        auto* rows = static_cast<std::uint8_t*>(locked.bits);
        for (int y = 0; y < kTextureHeight; ++y)
        {
            auto* row = reinterpret_cast<std::uint32_t*>(rows + static_cast<std::size_t>(y) * locked.pitch);
            std::fill(row, row + kTextureWidth, 0u);
            if (y < kToastHeight)
                std::memcpy(row, toast.pixels.data() + static_cast<std::size_t>(y) * kToastWidth, kToastWidth * 4);
        }
        VtableFunction<UnlockTextureRectFunction>(g_texture, 17)(g_texture, 0);
        return true;
    }

    // The area shown on screen: the presented part of the back buffer, but only
    // when the back buffer is the current render target.
    bool PresentedArea(void* device, const RECT* source, RECT& area)
    {
        void* backBuffer = nullptr;
        void* renderTarget = nullptr;
        bool ok = SUCCEEDED(VtableFunction<GetBackBufferFunction>(device, 16)(device, 0, 0, &backBuffer)) && backBuffer &&
            SUCCEEDED(VtableFunction<GetRenderTargetFunction>(device, 32)(device, &renderTarget)) && renderTarget == backBuffer;
        if (ok)
        {
            std::uint8_t description[32]{};
            ok = SUCCEEDED(VtableFunction<GetDescFunction>(backBuffer, 8)(backBuffer, description));
            UINT width = 0, height = 0;
            std::memcpy(&width, description + 24, sizeof(width));
            std::memcpy(&height, description + 28, sizeof(height));
            area = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
            if (source)
            {
                area.left = (std::max)(area.left, source->left);
                area.top = (std::max)(area.top, source->top);
                area.right = (std::min)(area.right, source->right);
                area.bottom = (std::min)(area.bottom, source->bottom);
            }
            ok = ok && area.right > area.left && area.bottom > area.top;
        }
        Release(renderTarget);
        Release(backBuffer);
        return ok;
    }

    void DrawToast(void* device, const RECT* source)
    {
        const ULONGLONG now = GetTickCount64();
        if (!g_current)
        {
            std::lock_guard lock(g_toastMutex);
            if (g_toastQueue.empty())
                return;
            g_current = std::move(g_toastQueue.front());
            g_toastQueue.pop_front();
            g_currentStart = now;
            g_currentUploaded = false;
            SetEvent(g_toastStartedEvent);
        }

        const ULONGLONG elapsed = now - g_currentStart;
        if (elapsed >= kShowMs + kFadeMs)
        {
            g_current.reset();
            return;
        }

        RECT area{};
        if (!PresentedArea(device, source, area) || !EnsureTexture(device))
            return;
        if (!g_currentUploaded)
        {
            if (!Upload(*g_current))
                return;
            g_currentUploaded = true;
        }

        const auto place = popup::Place(g_position, static_cast<float>(area.left), static_cast<float>(area.top),
            static_cast<float>(area.right - area.left), static_cast<float>(area.bottom - area.top));
        const float width = place.width;
        const float height = place.height;
        float slide = elapsed < kSlideMs ? static_cast<float>(elapsed) / kSlideMs : 1.0f;
        slide = 1.0f - (1.0f - slide) * (1.0f - slide) * (1.0f - slide);
        float opacity = (std::min)(1.0f, static_cast<float>(elapsed) / 200.0f);
        if (elapsed > kShowMs)
            opacity *= 1.0f - static_cast<float>(elapsed - kShowMs) / kFadeMs;
        const float left = std::floor(place.left);
        const float top = std::floor(place.top + (1.0f - slide) * place.hidden);

        const DWORD color = (static_cast<DWORD>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f)) << 24) | 0xFFFFFF;
        const float u = static_cast<float>(kToastWidth) / kTextureWidth;
        const float v = static_cast<float>(kToastHeight) / kTextureHeight;
        const Vertex a{ left - 0.5f, top - 0.5f, 0.0f, 1.0f, color, 0.0f, 0.0f };
        const Vertex b{ left + width - 0.5f, top - 0.5f, 0.0f, 1.0f, color, u, 0.0f };
        const Vertex c{ left + width - 0.5f, top + height - 0.5f, 0.0f, 1.0f, color, u, v };
        const Vertex d{ left - 0.5f, top + height - 0.5f, 0.0f, 1.0f, color, 0.0f, v };
        const Vertex vertices[] = { a, b, c, a, c, d };

        DWORD stateToken = 0;
        if (FAILED(VtableFunction<CreateStateBlockFunction>(device, 57)(device, 1, &stateToken)))
            return;
        if (FAILED(VtableFunction<SceneFunction>(device, 34)(device)))
        {
            VtableFunction<DeleteStateBlockFunction>(device, 56)(device, stateToken);
            return;
        }

        const auto setRenderState = VtableFunction<SetRenderStateFunction>(device, 50);
        const auto setStage = VtableFunction<SetTextureStageStateFunction>(device, 63);
        Viewport8 viewport{ 0, 0, static_cast<DWORD>(area.right), static_cast<DWORD>(area.bottom), 0.0f, 1.0f };
        VtableFunction<SetViewportFunction>(device, 40)(device, &viewport);
        setRenderState(device, 7, 0);   // ZENABLE
        setRenderState(device, 14, 0);  // ZWRITEENABLE
        setRenderState(device, 15, 0);  // ALPHATESTENABLE
        setRenderState(device, 22, 1);  // CULLMODE = NONE
        setRenderState(device, 27, 1);  // ALPHABLENDENABLE
        setRenderState(device, 28, 0);  // FOGENABLE
        setRenderState(device, 137, 0); // LIGHTING
        setRenderState(device, 136, 0); // CLIPPING
        setRenderState(device, 19, 5);  // SRCBLEND = SRCALPHA
        setRenderState(device, 20, 6);  // DESTBLEND = INVSRCALPHA
        VtableFunction<SetTextureFunction>(device, 61)(device, 0, g_texture);
        VtableFunction<SetTextureFunction>(device, 61)(device, 1, nullptr);
        setStage(device, 0, 1, 2);  // COLOROP = SELECTARG1
        setStage(device, 0, 2, 2);  // COLORARG1 = TEXTURE
        setStage(device, 0, 4, 4);  // ALPHAOP = MODULATE
        setStage(device, 0, 5, 2);  // ALPHAARG1 = TEXTURE
        setStage(device, 0, 6, 0);  // ALPHAARG2 = DIFFUSE
        setStage(device, 0, 13, 3); // ADDRESSU = CLAMP
        setStage(device, 0, 14, 3); // ADDRESSV = CLAMP
        setStage(device, 0, 16, 2); // MAGFILTER = LINEAR
        setStage(device, 0, 17, 2); // MINFILTER = LINEAR
        setStage(device, 0, 18, 0); // MIPFILTER = NONE
        setStage(device, 1, 1, 1);  // stage 1 COLOROP = DISABLE
        setStage(device, 1, 4, 1);  // stage 1 ALPHAOP = DISABLE
        VtableFunction<SetShaderFunction>(device, 76)(device, 0x144); // XYZRHW | DIFFUSE | TEX1
        VtableFunction<SetShaderFunction>(device, 88)(device, 0);
        const HRESULT drawn = VtableFunction<DrawPrimitiveUPFunction>(device, 72)(device, 4, 2, vertices, sizeof(Vertex));
        VtableFunction<SceneFunction>(device, 35)(device);
        VtableFunction<ApplyStateBlockFunction>(device, 54)(device, stateToken);
        VtableFunction<DeleteStateBlockFunction>(device, 56)(device, stateToken);

        if (FAILED(drawn) && !g_drawFailureLogged)
        {
            g_drawFailureLogged = true;
            log::Write("WARN", "[Achievements] Direct3D could not draw the popup.");
        }
    }

    HRESULT WINAPI PresentHook(void* device, const RECT* source, const RECT* destination,
        HWND overrideWindow, const RGNDATA* dirtyRegion)
    {
        if (InterlockedCompareExchange(&g_installed, 0, 0) != 0)
            DrawToast(device, source);
        return g_originalPresent
            ? g_originalPresent(device, source, destination, overrideWindow, dirtyRegion)
            : E_FAIL;
    }

    bool ReplaceVtableEntry(void* instance, std::size_t index, void* replacement, void** original)
    {
        auto** slot = &(*reinterpret_cast<void***>(instance))[index];
        if (*slot == replacement)
            return true;
        DWORD oldProtection = 0;
        if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &oldProtection))
            return false;
        *original = *slot;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(slot),
            static_cast<LONG>(reinterpret_cast<std::uintptr_t>(replacement)));
        DWORD ignored = 0;
        VirtualProtect(slot, sizeof(*slot), oldProtection, &ignored);
        return true;
    }

    void AttachPresent(void* device)
    {
        if (!device || InterlockedCompareExchange(&g_attachInProgress, 1, 0) != 0)
            return;
        // A device sharing an already hooked vtable already runs through the hook.
        // Hooking it again would capture later Present hooks as the original and loop.
        auto* const vtable = *reinterpret_cast<void**>(device);
        if (!(vtable == g_hookedVtable && g_originalPresent))
        {
            // The original is stored before the hook goes live, so the first call
            // through the hook already has somewhere to go.
            if (ReplaceVtableEntry(device, 15, reinterpret_cast<void*>(&PresentHook),
                    reinterpret_cast<void**>(&g_originalPresent)) && g_originalPresent)
            {
                g_hookedVtable = vtable;
                log::Write("INFO", "[Achievements] Popup renderer attached to Direct3D 8 Present.");
            }
            else if (!g_originalPresent)
                log::Write("WARN", "[Achievements] Could not hook Direct3D 8 Present; popups will not show.");
        }
        InterlockedExchange(&g_attachInProgress, 0);
    }

    std::optional<PatternMatch> FindOnce(HMODULE executable, const char* signature, const char* name)
    {
        const auto pattern = BytePattern::Parse(signature);
        if (!pattern)
            return std::nullopt;
        const auto matches = FindPattern(executable, *pattern);
        if (matches.size() != 1)
        {
            log::Write("WARN", std::string("[Achievements] ") + name + " signature must match once; found " +
                std::to_string(matches.size()) + ".");
            return std::nullopt;
        }
        return matches.front();
    }

    std::uintptr_t Operand(const PatternMatch& match, std::size_t offset)
    {
        std::uint32_t value = 0;
        std::memcpy(&value, reinterpret_cast<const void*>(match.address + offset), sizeof(value));
        return value;
    }

    // Boss times, rewards and costume. The other achievements work without them.
    void FindOptionalGameData(HMODULE executable, std::uintptr_t saves)
    {
        // Adds this frame's seconds to a boss timer.
        const auto bossTimer = FindOnce(executable,
            "56 8B 74 24 08 E8 ?? ?? ?? ?? D8 04 B5 ?? ?? ?? ?? D9 1C B5 ?? ?? ?? ?? 5E C3", "Boss timer");
        if (bossTimer && Operand(*bossTimer, 13) == saves + 0x20)
            g_game.bossTimes = reinterpret_cast<const volatile float*>(saves + 0x20);

        // Counts defeated enemies toward the Heather Beam; its unlock flags come just before the count.
        const auto beamKills = FindOnce(executable,
            "0F B7 15 ?? ?? ?? ?? 3B D0 7E 03 66 8B C2 66 3D 4D 01", "Heather Beam");
        if (beamKills && Operand(*beamKills, 3) == saves - 0x2A)
            g_game.unlocks = reinterpret_cast<const volatile std::uint16_t*>(saves - 0x2C);

        // Picks the beam for the costume being worn, then stores the current room.
        const auto roomSetup = FindOnce(executable,
            "6A 04 E8 ?? ?? ?? ?? 83 C4 04 85 C0 74 13 E8 ?? ?? ?? ?? 3C 03 0F 94 C0 FE C0 A2 ?? ?? ?? ?? EB 07 "
            "C6 05 ?? ?? ?? ?? 00 E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? A3 ?? ?? ?? ??", "Costume and room");
        if (roomSetup)
        {
            g_game.room = reinterpret_cast<const volatile std::uint32_t*>(Operand(*roomSetup, 51));
            g_game.costume = reinterpret_cast<const volatile std::uint8_t*>(saves - 0x0A);
            // The costume is read through a one-line function: mov al,[costume]; ret.
            const auto* getter = reinterpret_cast<const std::uint8_t*>(roomSetup->address + 19 + Operand(*roomSetup, 15));
            std::uint32_t address = 0;
            std::memcpy(&address, getter + 1, sizeof(address));
            if (getter[0] != 0xA0 || address != saves - 0x0A || getter[5] != 0xC3)
                g_game.costume = nullptr;
        }

        if (!g_game.bossTimes || !g_game.room || !g_game.unlocks || !g_game.costume)
            log::Write("WARN", "[Achievements] Some game values were not found; boss, Heather Beam or costume achievements may not unlock.");
    }

    bool FindGameData(HMODULE executable)
    {
        // The stats reset at New Game: saves, continues, items, shooting and fighting kills,
        // then play time and damage taken.
        const auto stats = FindOnce(executable,
            "66 89 1D ?? ?? ?? ?? 66 89 1D ?? ?? ?? ?? 66 89 1D ?? ?? ?? ?? 66 89 1D ?? ?? ?? ?? "
            "66 89 1D ?? ?? ?? ?? 66 89 1D ?? ?? ?? ?? 89 1D ?? ?? ?? ?? 66 89 15 ?? ?? ?? ?? "
            "C7 05 ?? ?? ?? ?? 00 00 00 00 C7 05 ?? ?? ?? ?? 00 00 00 00 "
            "C7 05 ?? ?? ?? ?? 00 00 00 00 C7 05 ?? ?? ?? ?? 00 00 00 00", "Game stats");
        // Records the ending: mov al,[esp+4]; movzx ecx,al; mov [ending],al.
        const auto ending = FindOnce(executable, "8A 44 24 04 0F B6 C8 A2 ?? ?? ?? ?? 8B C1", "Ending");
        // Item check: inventory bitmask indexed by item number.
        const auto inventory = FindOnce(executable,
            "8B 44 24 04 8B D0 C1 FA 05 8B 14 95 ?? ?? ?? ?? 8B C8 83 E1 1F D3 EA F6 C2 01 75 03 33 C0 C3", "Inventory");
        if (!stats || !ending || !inventory)
            return false;

        const auto saves = Operand(*stats, 3);
        if (Operand(*stats, 10) != saves + 2 || Operand(*stats, 17) != saves + 4 || Operand(*stats, 24) != saves + 6 ||
            Operand(*stats, 31) != saves + 8 || Operand(*stats, 57) != saves + 0x10 || Operand(*stats, 87) != saves + 0x1C)
        {
            log::Write("WARN", "[Achievements] Game stats are not laid out as expected.");
            return false;
        }

        g_game.saves = reinterpret_cast<const volatile std::uint16_t*>(saves);
        g_game.continues = reinterpret_cast<const volatile std::uint16_t*>(saves + 2);
        g_game.items = reinterpret_cast<const volatile std::uint16_t*>(saves + 4);
        g_game.shootingKills = reinterpret_cast<const volatile std::uint16_t*>(saves + 6);
        g_game.fightingKills = reinterpret_cast<const volatile std::uint16_t*>(saves + 8);
        g_game.playTime = reinterpret_cast<const volatile float*>(saves + 0x10);
        g_game.damage = reinterpret_cast<const volatile float*>(saves + 0x1C);
        g_game.ending = reinterpret_cast<const volatile std::uint8_t*>(Operand(*ending, 8));
        g_game.inventory = reinterpret_cast<const volatile std::uint32_t*>(Operand(*inventory, 12));
        FindOptionalGameData(executable, saves);
        return true;
    }

    bool HookGameClear(HMODULE executable)
    {
        // Results screen setup: records a completed game when arriving from the ending.
        const auto call = FindOnce(executable,
            "83 F8 13 C6 05 ?? ?? ?? ?? 01 66 C7 05 ?? ?? ?? ?? FF FF 88 1D ?? ?? ?? ?? 89 1D ?? ?? ?? ?? 75 05 E8",
            "Game completed");
        if (!call)
            return false;
        const auto at = call->address + 33;
        std::int32_t relative = 0;
        std::memcpy(&relative, reinterpret_cast<const void*>(at + 1), sizeof(relative));
        g_originalGameClear = reinterpret_cast<GameClearFunction>(at + 5 + relative);

        std::uint8_t code[5]{};
        if (!detail::EncodeRelativeJump(code, at, reinterpret_cast<const void*>(&GameClearHook)))
            return false;
        code[0] = 0xE8;
        return WriteMemory(at, code, sizeof(code));
    }
}

bool InstallAchievements(HMODULE executable, const std::wstring& gameDirectory, int soundMode, int position)
{
    if (!FindGameData(executable) || !HookGameClear(executable))
    {
        log::Write("WARN", "[Achievements] Achievements are off for this launch.");
        return false;
    }

    const auto root = gameDirectory + L"\\SH3 Enhanced Data\\Achievements";
    CreateDirectoryW((gameDirectory + L"\\SH3 Enhanced Data").c_str(), nullptr);
    CreateDirectoryW(root.c_str(), nullptr);
    g_progressPath = root + L"\\Progress.ini";
    g_iconDirectory = root + L"\\Icons";
    g_soundMode = (soundMode >= 0 && soundMode <= 2) ? soundMode : 1;
    g_position = (position >= 0 && position < popup::kPositionCount) ? position : popup::kBottomRight;
    g_soundPath = FindSound(root + L"\\Sounds", g_soundMode);

    g_toastStartedEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const HANDLE worker = g_toastStartedEvent ? CreateThread(nullptr, 0, AchievementWorker, nullptr, 0, nullptr) : nullptr;
    if (!worker)
    {
        log::Write("WARN", "[Achievements] Could not start the achievement tracker.");
        return false;
    }
    CloseHandle(worker);

    InterlockedExchange(&g_installed, 1);
    const char* sounds[] = { "off", "Xbox 360", "PlayStation 3" };
    log::Write("INFO", std::string("[Achievements] Tracking 22 achievements; unlock sound ") + sounds[g_soundMode] +
        ", popup position " + std::to_string(g_position) + ".");
    return true;
}

void HookAchievementsDevice(void* device)
{
    if (!device)
        return;
    // Hooked whenever the device is made, before the widescreen hook, so the
    // popup is drawn last and stays on top. It draws nothing until installed.
    InterlockedExchangePointer(&g_activeDevice, device);
    AttachPresent(device);
}
}
