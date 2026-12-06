#include <cstdio>
#include <cstring>
#include <vector>

#include "TestMain.h"

namespace stctest {

namespace {
struct Entry {
    const char* name;
    TestFn fn;
};
std::vector<Entry>& registry() {
    static std::vector<Entry> r;
    return r;
}
int g_failures = 0;
int g_testFailures = 0;
}  // namespace

TestReg::TestReg(const char* name, TestFn fn) { registry().push_back({name, fn}); }

void reportFailure(const char* file, int line, const std::string& what) {
    ++g_failures;
    if (g_failures <= 200) std::printf("  FAIL %s:%d: %s\n", file, line, what.c_str());
}

int failureCount() { return g_failures; }

}  // namespace stctest

int main(int argc, char** argv) {
    using namespace stctest;
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    for (auto& e : registry()) {
        if (filter && !std::strstr(e.name, filter)) continue;
        int before = g_failures;
        e.fn();
        ++run;
        if (g_failures != before) {
            ++g_testFailures;
            std::printf("[FAIL] %s\n", e.name);
        } else {
            std::printf("[ ok ] %s\n", e.name);
        }
    }
    std::printf("\n%d tests, %d failed, %d failed checks\n", run, g_testFailures, g_failures);
    return g_failures ? 1 : 0;
}
