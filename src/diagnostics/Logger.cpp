#include "diagnostics/Logger.h"

#include "config/AppPaths.h"

#include <cstdarg>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <vector>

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
        if (limits_.maxPartBytes &&
            _ftelli64(savedLogFile_) >= static_cast<__int64>(limits_.maxPartBytes)) {
            OpenNextPartLocked();
        }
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
    directory_ = LogDirectory();
    CreateDirectoryW(directory_.c_str(), nullptr);
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t stem[80]{};
    swprintf_s(stem, L"LowLatencyCapture_%04u%02u%02u_%02u%02u%02u",
               time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
               time.wSecond);
    sessionStem_ = stem;
    part_ = 1;
    const std::wstring path = directory_ + L"\\" + sessionStem_ + L".log";
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wt, ccs=UTF-8") != 0 || !file) {
        return false;
    }

    savedLogFile_ = file;
    PrintLocked(stderr, L"[log] saving diagnostics: %s\n", path.c_str());
    return true;
}

bool Logger::OpenNextPartLocked() {
    if (!savedLogFile_ || directory_.empty()) return false;
    fclose(savedLogFile_);
    savedLogFile_ = nullptr;
    ++part_;
    wchar_t suffix[24]{};
    swprintf_s(suffix, L"_part%02zu.log", part_);
    const std::wstring path = directory_ + L"\\" + sessionStem_ + suffix;
    const bool opened = _wfopen_s(&savedLogFile_, path.c_str(), L"wt, ccs=UTF-8") == 0 && savedLogFile_;
    PruneLocked();
    return opened;
}

void Logger::PruneLocked() {
    namespace fs = std::filesystem;
    std::error_code error;
    if (directory_.empty()) return;
    struct File { fs::path path; fs::file_time_type time; };
    std::vector<File> files;
    const auto cutoff = fs::file_time_type::clock::now() - std::chrono::hours(24 * limits_.maxAgeDays);
    for (const auto& entry : fs::directory_iterator(directory_, error)) {
        if (error || !entry.is_regular_file(error)) continue;
        const std::wstring name = entry.path().filename().wstring();
        if (name.rfind(L"LowLatencyCapture_", 0) != 0 || entry.path().extension() != L".log") continue;
        const auto time = entry.last_write_time(error);
        if (!error && time < cutoff) { fs::remove(entry.path(), error); continue; }
        if (!error) files.push_back({entry.path(), time});
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.time < b.time; });
    while (files.size() > limits_.maxFiles) {
        fs::remove(files.front().path, error);
        files.erase(files.begin());
    }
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
