# Stage 2 Review Fixes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Resolve the Stage 2 review findings by giving logging state an explicit `Logger` owner, making settings tests collision-safe, and removing one misleading comment without changing runtime behavior or capture latency.

**Architecture:** A non-copyable `Logger` owns the optional saved-log `FILE*` and its mutex. Existing free functions remain as compatibility wrappers around one function-local default `Logger`, keeping all current call sites stable while allowing later modules to receive `Logger&`. The settings test owns a unique Win32 temporary file through a small RAII class.

**Tech Stack:** C++17, Win32 API, CMake/CTest, Visual Studio 2022 Build Tools, PowerShell

## Global Constraints

- The product goal remains: display the capture-card image with the simplest possible path and the lowest possible latency.
- Do not change capture, decode, render, or audio callback control flow.
- Do not add queues, copies, locks, allocations, worker threads, or logging to any video/audio hot path.
- Preserve every existing log message, destination, flush, filename, and failure behavior.
- Preserve all INI keys, defaults, migration rules, and window-position persistence semantics.
- Keep the existing free logging function signatures so `src/main.cpp` call sites do not need mechanical rewrites.
- Build Release x64 with MSVC `/W4`; all CTest targets and `tools/verify-refactor.ps1` must pass.
- Design authority: `docs/superpowers/specs/2026-08-15-stage2-review-fixes-design.md`.

---

## File Map

- `src/diagnostics/Logger.h`: declares the owning `Logger` type and compatibility free functions.
- `src/diagnostics/Logger.cpp`: implements ownership, formatting, saved-file duplication, and the default logger wrappers.
- `tests/LoggerTests.cpp`: verifies the concrete logger interface, direct printing, disabled opening, and idempotent close.
- `tests/SettingsRoundTrip.cpp`: creates and removes unique settings files per test process.
- `CMakeLists.txt`: registers `LoggerTests` with CTest.
- `src/main.cpp`: removes only the stray PCM ring-buffer section heading.

---

### Task 1: Make the settings test use unique temporary files

**Files:**
- Modify: `tests/SettingsRoundTrip.cpp:21-26`
- Modify: `tests/SettingsRoundTrip.cpp:79-97`

**Interfaces:**
- Consumes: Win32 `GetTempPathW`, `GetTempFileNameW`, `GetFileAttributesW`, and `DeleteFileW`.
- Produces: `TemporarySettingsFile::Path() const -> const std::wstring&`; each instance owns one unique temporary file.

- [ ] **Step 1: Change the test body to require a temporary-file owner before defining it**

Replace the fixed-path setup and manual deletion in `wmain()` with the following usage. Leave the old `TemporarySettingsPath()` function temporarily in place so this step fails because `TemporarySettingsFile` does not exist yet.

```cpp
    TemporarySettingsFile settingsFile;
    TemporarySettingsFile collisionProbe;
    const std::wstring& path = settingsFile.Path();
    REQUIRE(path != collisionProbe.Path());
    REQUIRE(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES);
    REQUIRE(GetFileAttributesW(collisionProbe.Path().c_str()) != INVALID_FILE_ATTRIBUTES);

    REQUIRE(SaveSettingsTo(expected, path));
```

Remove both existing `DeleteFileW(path.c_str());` calls. The rest of the save, reload, and window-position assertions must remain unchanged.

- [ ] **Step 2: Build the test to verify the new interface is missing**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
```

Expected: compilation fails in `tests/SettingsRoundTrip.cpp` because `TemporarySettingsFile` is undeclared. If it fails for any other reason, diagnose that failure before continuing.

- [ ] **Step 3: Replace the fixed-path helper with the RAII owner**

Replace `TemporarySettingsPath()` with this exact class in the anonymous namespace:

```cpp
class TemporarySettingsFile {
public:
    TemporarySettingsFile() {
        wchar_t directory[MAX_PATH]{};
        const DWORD length = GetTempPathW(ARRAYSIZE(directory), directory);
        REQUIRE(length > 0 && length < ARRAYSIZE(directory));

        wchar_t path[MAX_PATH]{};
        REQUIRE(GetTempFileNameW(directory, L"LLC", 0, path) != 0);
        path_ = path;
    }

    ~TemporarySettingsFile() {
        if (!path_.empty()) {
            DeleteFileW(path_.c_str());
        }
    }

    TemporarySettingsFile(const TemporarySettingsFile&) = delete;
    TemporarySettingsFile& operator=(const TemporarySettingsFile&) = delete;

    const std::wstring& Path() const {
        return path_;
    }

private:
    std::wstring path_;
};
```

Keep `Require` above this class because its constructor calls `REQUIRE`. Do not add move operations; the test uses stable stack objects only.

- [ ] **Step 4: Build and run the settings test**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
$ctest = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-refactor -C Release -R SettingsRoundTripTests --output-on-failure
```

Expected: Release build passes and `SettingsRoundTripTests` reports `Passed`.

- [ ] **Step 5: Confirm the fixed filename and manual cleanup are gone**

Run:

```powershell
rg -n "LowLatencyCaptureViewer_SettingsRoundTrip.ini|TemporarySettingsPath|DeleteFileW\(path\.c_str" tests/SettingsRoundTrip.cpp
```

Expected: no matches. `DeleteFileW(path_.c_str())` inside the RAII destructor remains and is intentionally not matched.

- [ ] **Step 6: Commit the collision-safe test**

```powershell
git add tests/SettingsRoundTrip.cpp
git commit -m "test: isolate settings round-trip files"
```

---

### Task 2: Move log state into an owning `Logger`

**Files:**
- Modify: `src/diagnostics/Logger.h:1-12`
- Modify: `src/diagnostics/Logger.cpp:1-70`
- Create: `tests/LoggerTests.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `EnsureUserDataDirectory()`, `LogDirectory()`, Win32 time/error APIs, and C stdio.
- Produces: `Logger::Open(bool) -> bool`, `Logger::Close()`, `Logger::Print(FILE*, const wchar_t*, ...) -> int`, `Logger::LogHr(const wchar_t*, HRESULT)`, plus unchanged compatibility functions `TeeFwprintf`, `HrText`, `LogHr`, `OpenSavedLog`, and `CloseSavedLog`.

- [ ] **Step 1: Add a logger interface test before declaring the class**

Create `tests/LoggerTests.cpp`:

```cpp
#include "diagnostics/Logger.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <type_traits>

namespace {

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

}  // namespace

int wmain() {
    static_assert(!std::is_copy_constructible_v<Logger>);
    static_assert(!std::is_copy_assignable_v<Logger>);

    Logger logger;
    REQUIRE(logger.Open(false));

    FILE* stream = nullptr;
    REQUIRE(tmpfile_s(&stream) == 0);
    REQUIRE(stream != nullptr);
    REQUIRE(logger.Print(stream, L"value=%d", 42) >= 0);
    std::rewind(stream);

    wchar_t line[32]{};
    REQUIRE(std::fgetws(line, static_cast<int>(std::size(line)), stream) != nullptr);
    REQUIRE(std::wcscmp(line, L"value=42") == 0);
    std::fclose(stream);

    logger.Close();
    logger.Close();
    return 0;
}
```

If MSVC does not expose `std::size` from the current includes, add `<iterator>`; do not replace the bounds check with a magic number.

- [ ] **Step 2: Register the test target**

Add this target inside the existing `if(BUILD_TESTING)` block in `CMakeLists.txt`, after `SettingsRoundTripTests`:

```cmake
    add_executable(LoggerTests
        tests/LoggerTests.cpp
        src/config/AppPaths.cpp
        src/diagnostics/Logger.cpp
    )
    target_include_directories(LoggerTests PRIVATE src)
    set_target_properties(LoggerTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(LoggerTests PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
    )
    target_link_libraries(LoggerTests PRIVATE shell32)
    if(MSVC)
        target_compile_options(LoggerTests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME LoggerTests COMMAND LoggerTests)
```

- [ ] **Step 3: Configure and build to verify the test fails against the old header**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1
```

Expected: `LoggerTests.cpp` fails to compile because `Logger` is undeclared. If CMake or another target fails first, fix only the test registration problem and rerun until the expected missing-class failure appears.

- [ ] **Step 4: Declare the owning class and preserve the wrapper API**

Replace `src/diagnostics/Logger.h` with:

```cpp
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

    FILE* savedLogFile_ = nullptr;
    std::mutex mutex_;
};

int TeeFwprintf(FILE* stream, const wchar_t* format, ...);
std::wstring HrText(HRESULT hr);
void LogHr(const wchar_t* where, HRESULT hr);
void OpenSavedLog(bool enabled);
void CloseSavedLog();
```

- [ ] **Step 5: Implement ownership and compatibility forwarding**

Replace `src/diagnostics/Logger.cpp` with the following structure. Preserve the existing timestamp format, file mode, message text, and `HrText` implementation verbatim.

```cpp
#include "diagnostics/Logger.h"

#include "config/AppPaths.h"

#include <cstdarg>

namespace {

Logger& DefaultLogger() {
    static Logger logger;
    return logger;
}

}  // namespace

Logger::~Logger() {
    Close();
}

int Logger::PrintV(FILE* stream, const wchar_t* format, va_list args) {
    std::lock_guard<std::mutex> lock(mutex_);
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
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (savedLogFile_) return true;
    }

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

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (savedLogFile_) {
            fclose(file);
            return true;
        }
        savedLogFile_ = file;
    }
    Print(stderr, L"[log] saving diagnostics: %s\n", path.c_str());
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
```

Do not introduce a separate global `FILE*`, mutex, pointer, or heap allocation. Do not change any logging call site in `src/main.cpp`.

- [ ] **Step 6: Build and run both CTest targets**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1
$ctest = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-refactor -C Release --output-on-failure
```

Expected: Release x64 `/W4` build succeeds; `LoggerTests` and `SettingsRoundTripTests` both report `Passed`.

- [ ] **Step 7: Check the ownership boundary**

Run:

```powershell
rg -n "g_savedLogFile|g_logMutex|new Logger|make_unique<Logger>|make_shared<Logger>" src
rg -n "savedLogFile_|mutex_" src/diagnostics/Logger.h src/diagnostics/Logger.cpp
```

Expected: the first command has no matches. The second shows member declarations and member-method uses only in `Logger.h/.cpp`.

- [ ] **Step 8: Commit the logger owner and its test**

```powershell
git add CMakeLists.txt src/diagnostics/Logger.h src/diagnostics/Logger.cpp tests/LoggerTests.cpp
git commit -m "refactor: give logger explicit ownership"
```

---

### Task 3: Remove the stray heading and perform the latency-preserving gate

**Files:**
- Modify: `src/main.cpp:507-511`
- Verify only: `src/main.cpp`, `src/diagnostics/Logger.*`, `tests/*`, `CMakeLists.txt`

**Interfaces:**
- Consumes: the completed Task 1 and Task 2 commits.
- Produces: a clean Stage 2 review-fix commit range ready for a new subagent review.

- [ ] **Step 1: Remove only the misplaced section heading**

Delete these three lines immediately before `MonikerDisplayName`:

```cpp
// -----------------------------------------------------------------------------
// Lock-protected PCM ring buffer.
// -----------------------------------------------------------------------------
```

Do not remove the same heading immediately before `class PcmRing`.

- [ ] **Step 2: Verify the remaining heading identifies the real ring buffer**

Run:

```powershell
rg -n -A 5 "Lock-protected PCM ring buffer" src/main.cpp
```

Expected: exactly one match, followed within five lines by `class PcmRing`.

- [ ] **Step 3: Verify no hot-path call sites changed across the review-fix range**

Set the base to the Stage 2 implementation commit and inspect the executable-code diff:

```powershell
git diff 49cb2e9 -- src/main.cpp
git diff 49cb2e9 -- src/app src/config
```

Expected:

- `src/main.cpp` shows only removal of the stray comment.
- `src/app` and `src/config` show no changes.
- No code inside `SampleGrabberCB`, `PcmRing`, `LatestNv12Sample`, `VideoSampleGrabberCB`, `MediaFoundationCompressedDecoder`, render/present functions, or WASAPI processing changes.

- [ ] **Step 4: Run the complete verification gate**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1
$ctest = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-refactor -C Release --output-on-failure
git diff --check
git status --short
```

Expected:

- Release x64 build succeeds with no `/W4` warnings.
- `SettingsRoundTripTests` and `LoggerTests` pass.
- `git diff --check` prints nothing.
- Before the final commit, `git status --short` lists only `M src/main.cpp`.

- [ ] **Step 5: Commit the comment correction**

```powershell
git add src/main.cpp
git commit -m "chore: correct PCM ring buffer heading"
```

- [ ] **Step 6: Confirm final repository state and review range**

Run:

```powershell
git status --short
git log --oneline 49cb2e9..HEAD
```

Expected: status is empty. The range contains the design/plan documentation commits and the three review-fix implementation commits. Stop here and ask the user whether to start the subagent code review; do not begin Phase 3.

---

## Completion Checklist

- [ ] `Logger` is non-copyable and owns both `savedLogFile_` and `mutex_`.
- [ ] Compatibility wrappers retain their current signatures and call sites.
- [ ] No new log call, allocation, lock, queue, or copy exists in a capture/decode/render/audio hot path.
- [ ] Settings tests use unique Win32 temporary filenames.
- [ ] The only remaining PCM ring-buffer heading precedes `class PcmRing`.
- [ ] Release x64 `/W4`, all CTest tests, refactor verification, and whitespace checks pass.
- [ ] The working tree is clean.
- [ ] Phase 3 has not started.
