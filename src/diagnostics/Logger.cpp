#include "diagnostics/Logger.h"

#include "config/AppPaths.h"

#include <cstdarg>

namespace {

Logger& DefaultLogger() {
    static Logger logger;
    return logger;
}

}

Logger::~Logger() {
    Close();
}

int Logger::PrintV(FILE* stream, const wchar_t* format, va_list args) {
    std::lock_guard<std::mutex> lock(mutex_);
    return PrintVLocked(stream, format, args);
}

int Logger::PrintLocked(FILE* stream, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    const int result = PrintVLocked(stream, format, args);
    va_end(args);
    return result;
}

int Logger::PrintVLocked(FILE* stream, const wchar_t* format, va_list args) {
    va_list fileArgs;
    va_copy(fileArgs, args);
    const int result = vfwprintf(stream, format, args);
    fflush(stream);
    if (savedLogFile_ && savedLogFile_ != stream) {
        vfwprintf(savedLogFile_, format, fileArgs);
        fflush(savedLogFile_);
    }
    va_end(fileArgs);
    return result;
}

int Logger::Print(FILE* stream, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    const int result = PrintV(stream, format, args);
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

void Logger::LogHr(const wchar_t* where, HRESULT hr) {
    Print(stderr, L"%s failed: 0x%08X %s\n", where,
          static_cast<unsigned>(hr), HrText(hr).c_str());
}

bool Logger::Open(bool enabled) {
    if (!enabled) return true;
    std::lock_guard<std::mutex> lock(mutex_);
    if (savedLogFile_) return true;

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
    if (_wfopen_s(&file, path.c_str(), L"wt, ccs=UTF-8") != 0 || !file) {
        return false;
    }

    savedLogFile_ = file;
    PrintLocked(stderr, L"[log] saving diagnostics: %s\n", path.c_str());
    return true;
}

void Logger::Close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (savedLogFile_) {
        fclose(savedLogFile_);
        savedLogFile_ = nullptr;
    }
}

int TeeFwprintf(FILE* stream, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    const int result = DefaultLogger().PrintV(stream, format, args);
    va_end(args);
    return result;
}

void LogHr(const wchar_t* where, HRESULT hr) {
    DefaultLogger().LogHr(where, hr);
}

void OpenSavedLog(bool enabled) {
    static_cast<void>(DefaultLogger().Open(enabled));
}

void CloseSavedLog() {
    DefaultLogger().Close();
}
