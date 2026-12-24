#ifndef SYSINFO_H
#define SYSINFO_H
#include <exec/types.h>
struct Screen;
/* Describes the machine and the screen in plain ASCII lines, for the report. */
void sysinfo(struct Screen *screen, char *out, ULONG cap);
/* One line about the screen, e.g. "1920x1080, 32 bity, RTG". */
void screen_line(struct Screen *screen, char *out, ULONG cap);
/* 0 when the clock is obviously wrong (before 2026), which breaks certificate checks. */
int clock_is_set(void);
/* Appends to a text of `cap` bytes, cutting what does not fit. */
void add(char *out, ULONG cap, const char *format, ...);
#endif
