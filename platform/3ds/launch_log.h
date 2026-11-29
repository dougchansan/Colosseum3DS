#ifndef C3_LAUNCH_LOG_H
#define C3_LAUNCH_LOG_H
/* Launch and exit steps, written synchronously to
 * sdmc:/3ds/Colosseum3DS/launch-trace.log. Unlike boot-trace.log (an
 * asynchronous ring drained by a writer thread), every line is opened,
 * appended and closed before the step it names runs, so after a freeze the
 * last line is the step that did not finish. The first line carries the
 * previous run's last line (exit_done after a clean exit). */
void c3_launch_log_begin(void);
void c3_launch_step(const char *step);
#endif
