#include "diagnostics/Logger.h"

#include "config/AppPaths.h"

#include <cstdarg>
#include <mutex>

namespace {
FILE* g_savedLogFile = nullptr;
std::mutex g_logMutex;
}

int TeeFwprintf(FILE* stream, const wchar_t* format, ...) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    va_list args;
    va_start(args, format);
    va_list fileArgs;
    va_copy(fileArgs, args);
    const int result = vfwprintf(stream, format, args);
    fflush(stream);
    if (g_savedLogFile && g_savedLogFile != stream) {
        vfwprintf(g_savedLogFile, format, fileArgs);
        fflush(g_savedLogFile);
    }
    va_end(fileArgs);
    va_end(args);
    return result;
}

std::wstring HrText(HRESULT hr) {
    wchar_t* message = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                   FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, hr, 0,
                   reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring text = message ? message : L"(unknown HRESULT)";
    if (message) LocalFree(message);
    return text;
}

void LogHr(const wchar_t* where, HRESULT hr) {
    TeeFwprintf(stderr, L"%s failed: 0x%08X %s\n", where,
                static_cast<unsigned>(hr), HrText(hr).c_str());
}

void OpenSavedLog(bool enabled) {
    if (!enabled || g_savedLogFile) return;
    EnsureUserDataDirectory();
    const std::wstring directory = LogDirectory();
    CreateDirectoryW(directory.c_str(), nullptr);
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t name[96]{};
    swprintf_s(name, L"LowLatencyCapture_%04u%02u%02u_%02u%02u%02u.log",
               time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
               time.wSecond);
    const std::wstring path = directory + L"\\" + name;
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wt, ccs=UTF-8") == 0 && file) {
        g_savedLogFile = file;
        TeeFwprintf(stderr, L"[log] saving diagnostics: %s\n", path.c_str());
    }
}

void CloseSavedLog() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_savedLogFile) {
        fclose(g_savedLogFile);
        g_savedLogFile = nullptr;
    }
}
