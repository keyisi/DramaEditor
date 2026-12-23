#pragma once

// Minimal test harness for the dependency-free layers.
//
// Rationale (docs/adr/0004): the domain and service libraries must build on a
// machine with no Qt, no GoogleTest and no network. Qt Test stays the choice for
// UI tests; this 80-line harness covers everything below the Qt adaptor so the
// `headless-domain` preset is a real gate.

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace microtest {

struct Case {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().push_back(Case{name, std::move(fn)});
    }
};

struct Failure {
    std::string message;
};

[[noreturn]] inline void fail(const char* file, int line, const std::string& message) {
    Failure failure;
    failure.message = std::string(file) + ":" + std::to_string(line) + ": " + message;
    throw failure;
}

template <typename T>
std::string toText(const T& value) {
    if constexpr (std::is_integral_v<T>) {
        return std::to_string(static_cast<long long>(value));
    } else if constexpr (std::is_same_v<T, std::string>) {
        return value;
    } else if constexpr (std::is_same_v<T, bool>) {
        return value ? "true" : "false";
    } else {
        return "<value>";
    }
}

inline int runAll(int argc, char** argv) {
    const std::string filter = argc > 1 ? argv[1] : std::string{};
    int passed = 0;
    int failed = 0;
    for (const auto& testCase : registry()) {
        if (!filter.empty() && testCase.name.find(filter) == std::string::npos) continue;
        try {
            testCase.fn();
            ++passed;
            std::printf("[  ok  ] %s\n", testCase.name.c_str());
        } catch (const Failure& failure) {
            ++failed;
            std::printf("[ FAIL ] %s\n         %s\n", testCase.name.c_str(),
                        failure.message.c_str());
        } catch (const std::exception& ex) {
            ++failed;
            std::printf("[ FAIL ] %s\n         unexpected exception: %s\n",
                        testCase.name.c_str(), ex.what());
        }
    }
    std::printf("\n%d passed, %d failed, %zu total\n", passed, failed, registry().size());
    return failed == 0 ? 0 : 1;
}

}  // namespace microtest

#define MT_TEST(name)                                                     \
    static void name();                                                   \
    static ::microtest::Registrar mt_registrar_##name(#name, name);        \
    static void name()

#define MT_CHECK(condition)                                               \
    do {                                                                  \
        if (!(condition)) {                                               \
            ::microtest::fail(__FILE__, __LINE__, "expected: " #condition); \
        }                                                                 \
    } while (false)

#define MT_EQ(actual, expected)                                           \
    do {                                                                  \
        const auto mt_a = (actual);                                       \
        const auto mt_e = (expected);                                     \
        if (!(mt_a == mt_e)) {                                            \
            ::microtest::fail(__FILE__, __LINE__,                         \
                              "expected " + ::microtest::toText(mt_e) +   \
                                  ", got " + ::microtest::toText(mt_a));  \
        }                                                                 \
    } while (false)

#define MT_NEAR(actual, expected, tolerance)                              \
    do {                                                                  \
        const double mt_a = static_cast<double>(actual);                  \
        const double mt_e = static_cast<double>(expected);                \
        if (std::fabs(mt_a - mt_e) > (tolerance)) {                       \
            ::microtest::fail(__FILE__, __LINE__, "values differ");       \
        }                                                                 \
    } while (false)
