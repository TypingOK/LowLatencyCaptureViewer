#pragma once

#include "config/AppSettings.h"

#include <string>

AppSettings LoadSettingsFrom(const std::wstring& path);
bool SaveSettingsTo(const AppSettings& settings, const std::wstring& path);
AppSettings LoadSettings();
void SaveSettings(const AppSettings& settings);
