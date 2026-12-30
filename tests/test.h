// Minimales Testgerüst ohne Fremdabhängigkeit.
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

struct TestCase {
    const char* name;
    std::function<void()> run;
};
std::vector<TestCase>& testCases();
struct TestRegistrar {
    TestRegistrar(const char* name, std::function<void()> fn) { testCases().push_back({name, std::move(fn)}); }
};
struct TestFailure {
    std::string message;
};

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name)                                                                  \
    static void TEST_CAT(test_, __LINE__)();                                        \
    static const TestRegistrar TEST_CAT(reg_, __LINE__)(name, TEST_CAT(test_, __LINE__)); \
    static void TEST_CAT(test_, __LINE__)()
#define CHECK(cond)                                                                                        \
    do {                                                                                                   \
        if (!(cond)) throw TestFailure{std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #cond}; \
    } while (false)
#define CHECK_ERROR(code_, expr)                                                                  \
    do {                                                                                          \
        bool ok_ = false;                                                                         \
        std::string got_ = "kein Fehler";                                                         \
        try {                                                                                     \
            (void)(expr);                                                                         \
        } catch (const e3dt::ModelError& e_) {                                                    \
            ok_ = e_.code() == (code_);                                                           \
            got_ = std::string(e3dt::toString(e_.code())) + " " + e_.what();                      \
        }                                                                                         \
        if (!ok_) throw TestFailure{std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": erwartet " + \
                                    e3dt::toString(code_) + ", erhalten: " + got_};               \
    } while (false)
