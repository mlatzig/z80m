// #######################################################################
// ###                                                                 ###
// ###                Host Unit Tests - Check Counting                 ###
// ###                                                                 ###
// #######################################################################
#include "testlib.h"

#include <stdio.h>

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static int g_test_failed;					// failed checks
static int g_test_run;						// all checks

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Counts one check.
void test_check(int ok, const char* name) {
    g_test_run++;
    if (!ok) {
        g_test_failed++;
        printf("FAIL %s\n", name);
    }
}

// Prints "<passed>/<run> checks passed".
int test_result() {
    printf("%d/%d checks passed\n", g_test_run-g_test_failed, g_test_run);
    return g_test_failed;
}
