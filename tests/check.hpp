#pragma once

// A small test harness, so the project needs nothing but a C++20 compiler and CMake.
//
//   TEST(name) { CHECK(x > 0); CHECK_EQ(f(2), 4); CHECK_THROWS(g()); }

#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace check {

struct Test {
    const char* name;
    void (*run)();
};

inline std::vector<Test>& registry() {
    static std::vector<Test> tests;
    return tests;
}

inline int failures = 0;

struct Register {
    Register(const char* name, void (*run)()) { registry().push_back({name, run}); }
};

template <class T>
std::string show(const T& value) {
    std::ostringstream out;
    if constexpr (std::is_convertible_v<const T&, std::string_view>) {
        out << '"' << std::string_view(value) << '"';
    } else if constexpr (requires { value.has_value(); *value; }) {
        if (value.has_value()) {
            out << show(*value);
        } else {
            out << "nothing";
        }
    } else if constexpr (requires { value.begin(); value.end(); }) {
        out << '[';
        bool first = true;
        for (const auto& item : value) {
            out << (first ? "" : ", ") << show(item);
            first = false;
        }
        out << ']';
    } else {
        out << value;
    }
    return out.str();
}

inline void fail(const char* file, int line, const std::string& message) {
    ++failures;
    std::cerr << file << ':' << line << ": " << message << '\n';
}

inline void that(bool ok, const char* expression, const char* file, int line) {
    if (!ok) {
        fail(file, line, std::string("CHECK(") + expression + ") failed");
    }
}

template <class A, class B>
void equal(const A& actual, const B& expected, const char* expression, const char* file, int line) {
    if (!(actual == expected)) {
        fail(file, line,
             std::string("CHECK_EQ(") + expression + ")\n  got:      " + show(actual) + "\n  expected: " + show(expected));
    }
}

template <class F>
void throws(F&& run, const char* expression, const char* file, int line) {
    try {
        run();
    } catch (...) {
        return;
    }
    fail(file, line, std::string("CHECK_THROWS(") + expression + ") did not throw");
}

}  // namespace check

#define TEST(name)                                      \
    static void name();                                 \
    static const check::Register name##_registered{#name, name}; \
    static void name()

#define CHECK(expression) check::that(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) check::equal((actual), (expected), #actual ", " #expected, __FILE__, __LINE__)
#define CHECK_THROWS(expression) check::throws([&] { (void)(expression); }, #expression, __FILE__, __LINE__)
