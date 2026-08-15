#pragma once

#include <string>

std::wstring AppDirectory();
std::wstring UserDataDirectory();
std::wstring LogDirectory();
void EnsureUserDataDirectory();
std::wstring SettingsPath();
void MigrateLegacySettings();
