#pragma once

#include <windows.h>

bool ShowAudioOnlyHelp(HINSTANCE instance, HWND owner, int currentVersion,
                       int& versionSeen, bool allowSuppression = true);
