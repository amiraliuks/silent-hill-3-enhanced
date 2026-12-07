#include "startup/startup.h"
#include "patches/patches.h"
#include "logger.h"
#include <Windows.h>
#include <string>

namespace
{
    sh3e::startup::BootstrapState g_bootstrap;

    void InstallEarlyHooks(sh3e::startup::BootstrapState& state)
    {
        wchar_t executablePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
        std::wstring directory = executablePath;
        const auto slash = directory.find_last_of(L"\\");
        
        if (slash == std::wstring::npos)
            return;

        directory.resize(slash);
        const auto iniPath = directory + L"\\SH3Enhanced.ini";
        const auto executable = GetModuleHandleW(nullptr);

        // Use the same parser as the startup thread so early hooks and later
        // patches always agree on these settings.
        const auto config = sh3e::LoadConfig(iniPath);

        state.safeModeFixInstalled = config.disableSafeMode
            ? sh3e::patches::InstallSafeModeDisable(executable)
            : false;

        if (config.registryRedirect)
            state.registryRedirectInstalled = sh3e::patches::InstallRegistryRedirect(executable, directory);

        const auto mode = config.windowMode;
        const bool customOutputSize = config.resolutionX > 0 && config.resolutionY > 0;
        const auto defaultWidth = mode == 0 ? GetSystemMetrics(SM_CXSCREEN) : config.windowedWidth;
        const auto defaultHeight = mode == 0 ? GetSystemMetrics(SM_CYSCREEN) : config.windowedHeight;

        sh3e::patches::SetMsaaDoFFixEnabled(config.disableMsaaForDof);
        sh3e::patches::SetWhiteBorderFixEnabled(config.fixWhiteBorder);
        state.windowModeHooksInstalled = sh3e::patches::InstallWindowModeHooks(executable, mode,
            customOutputSize ? config.resolutionX : defaultWidth,
            customOutputSize ? config.resolutionY : defaultHeight,
            config.anisotropicTextureFiltering);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        sh3e::log::SetStartupStart();
        DisableThreadLibraryCalls(module);
        g_bootstrap.pluginModule = module;

        const auto executable = GetModuleHandleW(nullptr);
        sh3e::patches::InstallContentFileRedirectHooks(executable);
        InstallEarlyHooks(g_bootstrap);

        if (const auto thread = CreateThread(nullptr, 0, sh3e::startup::InitializePlugin, &g_bootstrap, 0, nullptr))
            CloseHandle(thread);
        else
            sh3e::patches::SignalContentArchiveReady();
    }
    
    return TRUE;
}