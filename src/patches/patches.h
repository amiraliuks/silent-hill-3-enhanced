#pragma once
#include "../config.h"
#include "../screen_state.h"
#include <Windows.h>
#include <string>
#include <utility>
#include <vector>

namespace sh3e::patches
{
    bool InstallOptionsMenuFreezeFix(HMODULE executable);
    bool InstallSafeModeDisable(HMODULE executable);
    bool InstallResolutionPatches(HMODULE executable, const Config& config, const ScreenState& screen);
    bool InstallWidescreenPatch(HMODULE executable, const Config& config, const ScreenState& screen);
    void HookWidescreenDevice(void* device);
    void NotifyRenderTargetSize(int width, int height);
    bool InstallFullscreenPauseMenuPatch(HMODULE executable, const ScreenState& screen);
    bool InstallDofResolutionPatch(HMODULE executable, int resolution);
    bool InstallShadowResolutionPatch(HMODULE executable, int resolution);
    bool InstallInventoryResolutionPatch(HMODULE executable, int resolution);
    bool InstallStatusScreenResolutionPatch(HMODULE executable, int resolution);
    bool InstallFogControlPatch(HMODULE executable, int complexity);
    bool InstallCutsceneBordersPatch(HMODULE executable, int mode);
    bool InstallFrameRatePatch(HMODULE executable, int mode);
    bool InstallMirrorRoomPatch(HMODULE executable, bool enabled, int frameRateMode);
    bool InstallContentFileRedirectHooks(HMODULE executable);
    void SetAudioArchiveRedirects(const std::vector<std::pair<std::wstring, std::wstring>>& redirects);
    void SetCostumeArchiveRedirects(const std::vector<std::pair<std::wstring, std::wstring>>& redirects);
    bool PreparePS2CostumeArchiveRedirects(const std::wstring& gameDirectory,
        std::vector<std::pair<std::wstring, std::wstring>>& redirects);
    bool InstallPS2CostumeResourcePaths(void* executable);
    bool InstallPS2CostumePasswordTable(void* executable);
    bool InstallPS2CostumeModelRuntime(void* executable);
    void SignalContentArchiveReady();
    bool InstallContentTextPatches(const std::wstring& gameDirectory, const Config& config);
    bool InstallSH2EasterEggUnlock(HMODULE executable);
    bool InstallRegistryRedirect(HMODULE executable, const std::wstring& gameDirectory);
    bool InstallWhiteBorderFix(HMODULE executable);
    void SetWhiteBorderFixEnabled(bool enabled);
    bool ApplyCpuAffinity(std::uint32_t affinityMask);
    bool InstallExceptionHandler(const std::wstring& gameDirectory);
    bool SeedRegistryRedirectPaths();
    bool RegistryRedirectWasUsed();
    bool InstallWindowModeHooks(HMODULE executable, int mode, int width, int height, bool anisotropicTextureFiltering);
    bool InstallAnisotropicFiltering(void* device, bool enabled);
    bool InstallControllerButtonIcons(HMODULE executable, int style, HMODULE pluginModule);
    bool HookControllerButtonIconsDevice(void* device);
    bool InstallControllerRebindFix(HMODULE executable);
    bool InstallCustomPictures(HMODULE executable, const std::wstring& gameDirectory);
    bool InstallCustomVideos(HMODULE executable, const std::wstring& gameDirectory, bool upscaledVideos, bool lisaVoice);
    bool InstallAchievements(HMODULE executable, const std::wstring& gameDirectory, int soundMode, int position);
    void HookAchievementsDevice(void* device);
    bool InstallHighResolutionFontRuntime(HMODULE executable, const std::wstring& gameDirectory, int scale);
    bool HookHighResolutionFontDevice(void* device);
    bool SetAnisotropicFilteringLive(bool enabled);
    void ReapplyAnisotropicFiltering(void* device);
    void SetMsaaDoFFixEnabled(bool enabled);
    bool EnforceNoMultisampling(DWORD* multiSampleType);
}
