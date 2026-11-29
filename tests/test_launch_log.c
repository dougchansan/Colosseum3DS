#include "colosseum3ds/launch_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static int last_is(const char *text, const char *expected)
{
    const char *line = NULL;
    size_t length = c3_launch_last_line(text, text ? strlen(text) : 0, &line);
    if (!expected) return length == 0 && line == NULL;
    return length == strlen(expected) && line && !memcmp(line, expected, length);
}

int main(void)
{
    /* A clean run ends with exit_done; a frozen one with the step it hung in. */
    CHECK(last_is("launch build=x\ninit_gfx uptime_ms=1\nexit_done uptime_ms=9\n", "exit_done uptime_ms=9"));
    CHECK(last_is("launch build=x\ninit_gfx uptime_ms=1\ninit_console uptime_ms=2", "init_console uptime_ms=2"));
    CHECK(last_is("a\r\nb\r\n\r\n", "b"));
    CHECK(last_is("only", "only"));
    CHECK(last_is("", NULL) && last_is("\n\r\n", NULL) && last_is(NULL, NULL));
    /* A tail read can start mid-line; the last full line is still found. */
    CHECK(last_is("tep uptime_ms=3\nexit_gfx uptime_ms=4\n", "exit_gfx uptime_ms=4"));
    {   char padded[8] = {'x', 'y', '\n', 0, 0, 0, 0, 0};   /* NULs after a short read */
        const char *line = NULL;
        CHECK(c3_launch_last_line(padded, sizeof padded, &line) == 2 && line == padded); }
    printf("launch log: %u checks passed\n", checks);
    return 0;
}
