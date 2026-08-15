#include "diagnostics/Logger.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>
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
