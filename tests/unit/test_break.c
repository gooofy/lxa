/* A Ctrl-C: whom lxa_cli.c gives it to.  Each case is a process of its own,
 * because the module remembers what came before. */
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#include "unity.h"

#include "lxa_cli.h"

extern bool g_program_exited, g_program_loaded;     /* lxa_dispatch.c */

void setUp(void) {}
void tearDown(void) {}

/* one that comes just before the vertical blank asks for it, then the main loop's question */
static void check(bool loaded, bool exited, bool taken, bool ends)
{
    int status;
    pid_t child = fork();

    if (child == 0)
    {
        lxa_cli_catch_signals();
        g_program_loaded = loaded;
        g_program_exited = exited;
        raise(SIGINT);
        status = lxa_cli_take_break() ? 1 : 0;
        _exit(status | (lxa_cli_must_end() ? 2 : 0));
    }
    TEST_ASSERT_EQUAL_INT(child, waitpid(child, &status, 0));
    TEST_ASSERT_TRUE(WIFEXITED(status));
    TEST_ASSERT_EQUAL_INT_MESSAGE(taken, WEXITSTATUS(status) & 1, "given to the program");
    TEST_ASSERT_EQUAL_INT_MESSAGE(ends, WEXITSTATUS(status) >> 1, "ends lxa");
}

static void test_a_running_program_gets_it(void)
{
    check(true, false, true, false);
}

static void test_after_the_program_it_ends_lxa(void)
{
    check(true, true, false, true);
}

static void test_before_the_program_it_ends_lxa(void)
{
    check(false, false, false, true);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_running_program_gets_it);
    RUN_TEST(test_after_the_program_it_ends_lxa);
    RUN_TEST(test_before_the_program_it_ends_lxa);
    return UNITY_END();
}
