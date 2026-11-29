#ifndef COLOSSEUM3DS_LAUNCH_LOG_H
#define COLOSSEUM3DS_LAUNCH_LOG_H
#include <stddef.h>

/* The last non-empty line of a text buffer (without its line ending).
 * Returns its length and points *line at it; 0 and *line = NULL if none.
 * The launch log uses it to carry the previous run's final step into the
 * next launch's first line, so a run that never reached exit_done shows. */
static inline size_t c3_launch_last_line(const char *text, size_t length, const char **line)
{
    size_t end = length;
    *line = NULL;
    if (!text) return 0;
    while (end && (text[end - 1] == '\n' || text[end - 1] == '\r' || text[end - 1] == '\0')) --end;
    if (!end) return 0;
    size_t start = end;
    while (start && text[start - 1] != '\n' && text[start - 1] != '\r') --start;
    *line = text + start;
    return end - start;
}

#endif
