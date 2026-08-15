#include "diagnostics/Logger.h"

#include <windows.h>

#include <algorithm>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

class TemporaryLocalAppData {
public:
    TemporaryLocalAppData() {
        wchar_t directory[MAX_PATH]{};
        const DWORD length = GetTempPathW(ARRAYSIZE(directory), directory);
        REQUIRE(length > 0 && length < ARRAYSIZE(directory));

        wchar_t path[MAX_PATH]{};
        REQUIRE(GetTempFileNameW(directory, L"LLC", 0, path) != 0);
        REQUIRE(DeleteFileW(path) != 0);
        REQUIRE(CreateDirectoryW(path, nullptr) != 0);
        path_ = path;

        const DWORD originalLength = GetEnvironmentVariableW(
            L"LOCALAPPDATA", originalValue_, ARRAYSIZE(originalValue_));
        hadOriginalValue_ = originalLength > 0 &&
                            originalLength < ARRAYSIZE(originalValue_);
        REQUIRE(SetEnvironmentVariableW(L"LOCALAPPDATA", path_.c_str()) != 0);
    }

    ~TemporaryLocalAppData() {
        SetEnvironmentVariableW(
            L"LOCALAPPDATA", hadOriginalValue_ ? originalValue_ : nullptr);
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TemporaryLocalAppData(const TemporaryLocalAppData&) = delete;
    TemporaryLocalAppData& operator=(const TemporaryLocalAppData&) = delete;

    std::filesystem::path LogDirectory() const {
        return std::filesystem::path(path_) /
               L"LowLatencyCaptureViewer" / L"logs";
    }

private:
    std::wstring path_;
    wchar_t originalValue_[32768]{};
    bool hadOriginalValue_ = false;
};

std::vector<std::filesystem::path> LogFiles(
    const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.is_regular_file()) files.push_back(entry.path());
    }
    return files;
}

bool FileContains(const std::filesystem::path& path, const wchar_t* marker) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rt, ccs=UTF-8") != 0 || !file) {
        return false;
    }
    wchar_t line[512]{};
    bool found = false;
    while (std::fgetws(line, static_cast<int>(std::size(line)), file)) {
        if (std::wcsstr(line, marker)) {
            found = true;
            break;
        }
    }
    std::fclose(file);
    return found;
}

uint64_t TotalBytes(const std::vector<std::filesystem::path>& files) {
    uint64_t total = 0;
    for (const auto& file : files) total += std::filesystem::file_size(file);
    return total;
}

void WriteFile(const std::filesystem::path& path, const char* text) {
    FILE* file = nullptr;
    REQUIRE(_wfopen_s(&file, path.c_str(), L"wb") == 0 && file);
    REQUIRE(std::fputs(text, file) >= 0);
    REQUIRE(std::fclose(file) == 0);
}

}  // namespace

int wmain() {
    static_assert(!std::is_copy_constructible_v<Logger>);
    static_assert(!std::is_copy_assignable_v<Logger>);
    static_assert(noexcept(std::declval<Logger&>().LogHr(L"test",E_FAIL)));
    static_assert(noexcept(LogHr(L"test",E_FAIL)));
    REQUIRE(IsManagedLogFileName(L"LowLatencyCapture_20260815_123456.log"));
    REQUIRE(IsManagedLogFileName(L"LowLatencyCapture_20260815_123456_part02.log"));
    REQUIRE(!IsManagedLogFileName(L"LowLatencyCapture_notes.log"));
    REQUIRE(!IsManagedLogFileName(L"LowLatencyCapture_20260815_123456_part.log"));
    REQUIRE(!IsManagedLogFileName(L"LowLatencyCapture_20260815_123456_part2.log"));
    REQUIRE(!IsManagedLogFileName(L"smoke-test.log"));

    Logger logger;
    REQUIRE(logger.Open(false));

    FILE* stream = nullptr;
    REQUIRE(tmpfile_s(&stream) == 0);
    REQUIRE(stream != nullptr);
    REQUIRE(logger.Print(stream, L"value=%d", 42) >= 0);
    logger.LogHr(nullptr,E_FAIL);
    std::rewind(stream);

    wchar_t line[32]{};
    REQUIRE(std::fgetws(line, static_cast<int>(std::size(line)), stream) != nullptr);
    REQUIRE(std::wcscmp(line, L"value=42") == 0);
    std::fclose(stream);

    logger.Close();
    logger.Close();

    TemporaryLocalAppData localAppData;
    Logger savedLogger;
    constexpr size_t workerCount = 32;
    std::barrier start(static_cast<std::ptrdiff_t>(workerCount + 1));
    std::vector<int> results(workerCount, 0);
    std::vector<std::thread> workers;
    workers.reserve(workerCount);
    for (size_t index = 0; index < workerCount; ++index) {
        workers.emplace_back([&savedLogger, &start, &results, index] {
            start.arrive_and_wait();
            results[index] = savedLogger.Open(true) ? 1 : 0;
        });
    }
    start.arrive_and_wait();
    for (auto& worker : workers) worker.join();

    REQUIRE(std::all_of(results.begin(), results.end(),
                        [](int result) { return result == 1; }));
    REQUIRE(savedLogger.Print(stderr, L"concurrent-marker=%d\n", 42) >= 0);
    savedLogger.Close();

    const auto logs = LogFiles(localAppData.LogDirectory());
    REQUIRE(logs.size() == 1);
    REQUIRE(FileContains(logs.front(), L"concurrent-marker=42"));
    REQUIRE(savedLogger.Open(true));
    const auto firstSession=LogFiles(localAppData.LogDirectory());
    REQUIRE(savedLogger.Open(false));
    FILE* disabledSink=nullptr; REQUIRE(tmpfile_s(&disabledSink)==0&&disabledSink); REQUIRE(savedLogger.Print(disabledSink,L"not-saved")>=0); std::fclose(disabledSink);
    REQUIRE(LogFiles(localAppData.LogDirectory()).size()==firstSession.size());
    Logger collisionLogger; REQUIRE(collisionLogger.Open(true)); collisionLogger.Close();
    REQUIRE(LogFiles(localAppData.LogDirectory()).size()>=2);

    LoggerLimits limits{};
    limits.maxPartBytes = 96;
    limits.maxFiles = 3;
    limits.maxTotalBytes = 160;
    limits.maxAgeDays = 7;
    Logger rotatingLogger(limits);
    REQUIRE(rotatingLogger.Open(true));
    FILE* rotationSink = nullptr;
    REQUIRE(tmpfile_s(&rotationSink) == 0 && rotationSink != nullptr);
    for (int index = 0; index < 12; ++index)
        REQUIRE(rotatingLogger.Print(rotationSink, L"record-%02d-한글-0123456789\n", index) >= 0);
    rotatingLogger.Close();
    std::fclose(rotationSink);
    const auto rotated = LogFiles(localAppData.LogDirectory());
    REQUIRE(rotated.size() <= limits.maxFiles);
    REQUIRE(TotalBytes(rotated) <= limits.maxTotalBytes);
    for (const auto& file : rotated) REQUIRE(std::filesystem::file_size(file) <= limits.maxPartBytes);

    Logger oversized(limits); REQUIRE(oversized.Open(true));
    const auto beforeOversized = TotalBytes(LogFiles(localAppData.LogDirectory()));
    FILE* oversizedSink=nullptr; REQUIRE(tmpfile_s(&oversizedSink)==0 && oversizedSink);
    REQUIRE(oversized.Print(oversizedSink,L"%0200d",1)>=0); oversized.Close(); std::fclose(oversizedSink);
    REQUIRE(TotalBytes(LogFiles(localAppData.LogDirectory())) == beforeOversized);

    std::error_code fsError;
    LoggerLimits impossible{}; impossible.maxFiles = 0;
    std::filesystem::remove_all(localAppData.LogDirectory(),fsError);
    REQUIRE(!fsError);
    std::filesystem::create_directories(localAppData.LogDirectory(),fsError);
    REQUIRE(!fsError);
    const auto managed = localAppData.LogDirectory() / L"LowLatencyCapture_20000101_000000.log";
    const auto unrelated = localAppData.LogDirectory() / L"user-notes.log";
    WriteFile(managed,"managed");
    WriteFile(unrelated,"unrelated");
    // Pruning uses last-write time, not the timestamp embedded in the name.
    // Pin this file to "now" so only maxFiles=0 can be responsible for removal.
    std::filesystem::last_write_time(
        managed, std::filesystem::file_time_type::clock::now(), fsError);
    REQUIRE(!fsError);
    Logger disabledByLimit(impossible);
    REQUIRE(!disabledByLimit.Open(true));
    REQUIRE(!std::filesystem::exists(managed));
    REQUIRE(std::filesystem::exists(unrelated));

    std::filesystem::remove_all(localAppData.LogDirectory(),fsError);
    REQUIRE(!fsError);
    std::filesystem::create_directories(localAppData.LogDirectory(),fsError);
    REQUIRE(!fsError);
    const auto expired = localAppData.LogDirectory() / L"LowLatencyCapture_20000101_000001.log";
    WriteFile(expired,"expired");
    std::filesystem::last_write_time(
        expired, std::filesystem::file_time_type::clock::now() -
                     std::chrono::hours(24 * 30), fsError);
    REQUIRE(!fsError);
    Logger agePruner;
    REQUIRE(agePruner.Open(true));
    agePruner.Close();
    REQUIRE(!std::filesystem::exists(expired));

    std::filesystem::remove_all(localAppData.LogDirectory(),fsError); REQUIRE(!fsError);
    std::filesystem::create_directories(localAppData.LogDirectory().parent_path(),fsError); REQUIRE(!fsError);
    FILE* obstruction=nullptr; REQUIRE(_wfopen_s(&obstruction,localAppData.LogDirectory().c_str(),L"wb")==0&&obstruction); std::fclose(obstruction);
    Logger obstructed; REQUIRE(!obstructed.Open(true));
    FILE* fallback=nullptr; REQUIRE(tmpfile_s(&fallback)==0&&fallback); REQUIRE(obstructed.Print(fallback,L"capture continues")>=0); std::fclose(fallback);
    return 0;
}
