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

bool IsDigits(std::wstring_view value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

}

bool IsManagedLogFileName(std::wstring_view name) noexcept {
    constexpr std::wstring_view prefix = L"LowLatencyCapture_";
    if (!name.starts_with(prefix) || !name.ends_with(L".log")) return false;
    const std::wstring_view body = name.substr(prefix.size(), name.size() - prefix.size() - 4);
    if (body.size() == 15 && body[8] == L'_' && IsDigits(body.substr(0, 8)) && IsDigits(body.substr(9, 6))) return true;
    const size_t part = body.find(L"_part");
    return part == 15 && body[8] == L'_' && IsDigits(body.substr(0, 8)) && IsDigits(body.substr(9, 6)) && IsDigits(body.substr(20));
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
    va_list savedArgs;
    va_copy(savedArgs, args);
    const int result = vfwprintf(stream, format, args);
    fflush(stream);
    if (savedLogFile_ && savedLogFile_ != stream) {
        va_list measureArgs;
        va_copy(measureArgs, savedArgs);
        const int chars = _vscwprintf(format, measureArgs);
        va_end(measureArgs);
        if (chars < 0) { fclose(savedLogFile_); savedLogFile_ = nullptr; return result; }
        std::vector<wchar_t> text(static_cast<size_t>(chars) + 1);
        va_list renderArgs;
        va_copy(renderArgs, savedArgs);
        vswprintf_s(text.data(), text.size(), format, renderArgs);
        va_end(renderArgs);
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), chars, nullptr, 0, nullptr, nullptr);
        if (bytes <= 0 || static_cast<uint64_t>(bytes) > limits_.maxPartBytes) return result;
        const __int64 position = _ftelli64(savedLogFile_);
        if (position > 0 && static_cast<uint64_t>(position) + static_cast<uint64_t>(bytes) > limits_.maxPartBytes && !OpenNextPartLocked()) return result;
        if (fputws(text.data(), savedLogFile_) == WEOF || fflush(savedLogFile_) != 0) { fclose(savedLogFile_); savedLogFile_ = nullptr; }
    }
    va_end(savedArgs);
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
    PruneLocked();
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
    PruneLocked();
    if (!savedLogFile_) return false;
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
        if (error) continue;
        const fs::file_status status = entry.symlink_status(error);
        if (error || status.type() != fs::file_type::regular) continue;
        const std::wstring name = entry.path().filename().wstring();
        if (!IsManagedLogFileName(name)) continue;
        const auto time = entry.last_write_time(error);
        if (!error && time < cutoff) { fs::remove(entry.path(), error); continue; }
        if (!error) files.push_back({entry.path(), time});
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.time < b.time; });
    uint64_t total = 0;
    for (const auto& file : files) total += static_cast<uint64_t>(fs::file_size(file.path, error));
    while (!files.empty() && (files.size() > limits_.maxFiles || total > limits_.maxTotalBytes)) {
        total -= static_cast<uint64_t>(fs::file_size(files.front().path, error));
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
