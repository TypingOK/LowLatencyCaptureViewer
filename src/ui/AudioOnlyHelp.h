#pragma once

#include <windows.h>

enum class AudioOnlyHelpInvocation { FirstRun, Manual };
bool ShowAudioOnlyHelp(HINSTANCE instance, HWND owner, int currentVersion,
                       int& versionSeen, AudioOnlyHelpInvocation invocation=AudioOnlyHelpInvocation::FirstRun);
