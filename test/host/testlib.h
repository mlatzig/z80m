// #######################################################################
// ###                                                                 ###
// ###                Host Unit Tests - Check Counting                 ###
// ###                                                                 ###
// #######################################################################
#ifndef TESTLIB_H
#define TESTLIB_H 1

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Counts one check and prints "FAIL <name>" when it failed.
 *
 * @param ok (I) Non-zero when the check passed.
 * @param name (I) Name of the check.
 */
void test_check(int ok, const char* name);

/**
 * Prints "<passed>/<run> checks passed".
 *
 * @return Number of failed checks (the exit code of a test program).
 */
int test_result();

#endif
