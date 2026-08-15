#include "config/AppPaths.h"

#include <windows.h>

std::wstring AppDirectory() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return L".";
    std::wstring directory(path, length);
    const size_t slash = directory.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : directory.substr(0, slash);
}

std::wstring UserDataDirectory() {
    static const std::wstring directory = [] {
        wchar_t buffer[32768]{};
        const DWORD length = GetEnvironmentVariableW(
            L"LOCALAPPDATA", buffer, ARRAYSIZE(buffer));
        return length > 0 && length < ARRAYSIZE(buffer)
            ? std::wstring(buffer, length) + L"\\LowLatencyCaptureViewer"
            : AppDirectory();
    }();
    return directory;
}

std::wstring LogDirectory() { return UserDataDirectory() + L"\\logs"; }

void EnsureUserDataDirectory() {
    CreateDirectoryW(UserDataDirectory().c_str(), nullptr);
}

std::wstring SettingsPath() { return UserDataDirectory() + L"\\settings.ini"; }

void MigrateLegacySettings() {
    EnsureUserDataDirectory();
    const std::wstring destination = UserDataDirectory() + L"\\settings.ini";
    const std::wstring legacy = AppDirectory() + L"\\settings.ini";
    if (_wcsicmp(destination.c_str(), legacy.c_str()) == 0) return;
    const DWORD destinationAttributes = GetFileAttributesW(destination.c_str());
    const DWORD legacyAttributes = GetFileAttributesW(legacy.c_str());
    if (destinationAttributes == INVALID_FILE_ATTRIBUTES &&
        legacyAttributes != INVALID_FILE_ATTRIBUTES &&
        (legacyAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        CopyFileW(legacy.c_str(), destination.c_str(), FALSE);
    }
}
