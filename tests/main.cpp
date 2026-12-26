// Runs the tests of one group, or all without an argument. The game is not needed.
#include <cstdio>
#include <string>

#include "check.h"

static test::Case* g_first;
static int g_failures;

namespace test {

Case::Case(const char* group, const char* name, void (*run)()) : group(group), name(name), run(run), next(g_first) {
    g_first = this;
}

void Fail(const char* file, int line, const std::string& what) {
    g_failures++;
    printf("%s:%d: %s\n", file, line, what.c_str());
}

}  // namespace test

int main(int n, char** a) {
    int count = 0;
    for (test::Case* c = g_first; c; c = c->next) {
        if (n > 1 && std::string(a[1]) != c->group)
            continue;
        int before = g_failures;
        c->run();
        count++;
        printf("%s %s.%s\n", g_failures == before ? "ok    " : "FAILED", c->group, c->name);
    }
    printf("%d tests, %d failures\n", count, g_failures);
    return count == 0 || g_failures ? 1 : 0;
}
