// Minimal test framework: TEST(name) { CHECK(...); CHECK_EQ(a, b); }
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace stctest {

using TestFn = void (*)();
struct TestReg {
    TestReg(const char* name, TestFn fn);
};
void reportFailure(const char* file, int line, const std::string& what);
int failureCount();

}  // namespace stctest

#define TEST(name)                                                  \
    static void name();                                             \
    static ::stctest::TestReg reg_##name(#name, name);              \
    static void name()

#define CHECK(c)                                                                  \
    do {                                                                          \
        if (!(c)) ::stctest::reportFailure(__FILE__, __LINE__, "CHECK(" #c ")"); \
    } while (0)

#define CHECK_EQ(a, b)                                                                                     \
    do {                                                                                                   \
        auto va_ = (a);                                                                                    \
        auto vb_ = (b);                                                                                    \
        if (!(va_ == vb_))                                                                                 \
            ::stctest::reportFailure(__FILE__, __LINE__,                                                   \
                                     std::string("CHECK_EQ(" #a ", " #b "): ") + std::to_string((long long)va_) + \
                                         " != " + std::to_string((long long)vb_));                         \
    } while (0)

#define CHECK_STR(a, b)                                                                                     \
    do {                                                                                                    \
        std::string sa_ = (a);                                                                              \
        std::string sb_ = (b);                                                                              \
        if (sa_ != sb_)                                                                                     \
            ::stctest::reportFailure(__FILE__, __LINE__,                                                    \
                                     std::string("CHECK_STR(" #a ", " #b "): \"") + sa_ + "\" != \"" + sb_ + "\""); \
    } while (0)
