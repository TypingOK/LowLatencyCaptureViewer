#pragma once

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

class Logger {
public:
    Logger() = default;
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    bool Open(bool enabled);
    void Close();
    int Print(FILE* stream, const wchar_t* format, ...);
    void LogHr(const wchar_t* where, HRESULT hr);

private:
    friend int TeeFwprintf(FILE* stream, const wchar_t* format, ...);

    int PrintV(FILE* stream, const wchar_t* format, va_list args);
    int PrintLocked(FILE* stream, const wchar_t* format, ...);
    int PrintVLocked(FILE* stream, const wchar_t* format, va_list args);

    FILE* savedLogFile_ = nullptr;
    std::mutex mutex_;
};

int TeeFwprintf(FILE* stream, const wchar_t* format, ...);
std::wstring HrText(HRESULT hr);
void LogHr(const wchar_t* where, HRESULT hr);
void OpenSavedLog(bool enabled);
void CloseSavedLog();
