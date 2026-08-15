#pragma once

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>

struct LoggerLimits {
    uint64_t maxPartBytes = 2ull * 1024 * 1024;
    size_t maxFiles = 5;
    uint64_t maxTotalBytes = 10ull * 1024 * 1024;
    int maxAgeDays = 7;
};

bool IsManagedLogFileName(std::wstring_view name) noexcept;

class Logger {
public:
    Logger() = default;
    explicit Logger(LoggerLimits limits) : limits_(limits) {}
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    bool Open(bool enabled);
    void Close();
    int Print(FILE* stream, const wchar_t* format, ...);
    void LogHr(const wchar_t* where, HRESULT hr) noexcept;

private:
    friend int TeeFwprintf(FILE* stream, const wchar_t* format, ...);

    int PrintV(FILE* stream, const wchar_t* format, va_list args);
    int PrintLocked(FILE* stream, const wchar_t* format, ...);
    int PrintVLocked(FILE* stream, const wchar_t* format, va_list args);
    bool OpenNextPartLocked(uint64_t firstRecordBytes);
    bool OpenUniquePartLocked(size_t firstPart);
    bool PruneLocked(uint64_t reservedBytes = 0, size_t reservedFiles = 0);
    void DisableSavedLogLocked() noexcept;
    uint64_t CurrentPartBytesLocked() const;

    FILE* savedLogFile_ = nullptr;
    LoggerLimits limits_{};
    std::wstring directory_;
    std::wstring sessionStem_;
    std::wstring currentPath_;
    size_t part_ = 0;
    std::mutex mutex_;
};

int TeeFwprintf(FILE* stream, const wchar_t* format, ...);
std::wstring HrText(HRESULT hr);
void LogHr(const wchar_t* where, HRESULT hr) noexcept;
void OpenSavedLog(bool enabled);
void CloseSavedLog();
