#pragma once

#include <string>

namespace sh3e
{
    struct Config;

    struct RuntimeDependencyStatus
    {
        bool discordPresenceAvailable = false;
        std::wstring warningMessage;
    };

    RuntimeDependencyStatus CheckRuntimeDependencies(const Config& config, const std::wstring& gameDirectory);
    void ShowRuntimeDependencyWarning(const RuntimeDependencyStatus& status);
    void ReportRuntimeDependencyLoadFailure(const wchar_t* feature, const std::wstring& path, unsigned long errorCode);
}
