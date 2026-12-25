#pragma once
#include <cstdio>
static int g_checks, g_failed;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) ++g_failed;
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
}
static int verdict() {
    if (g_failed) printf("FAIL: %d of %d\n", g_failed, g_checks);
    else printf("PASS: %d of %d\n", g_checks, g_checks);
    return g_failed ? 1 : 0;
}
