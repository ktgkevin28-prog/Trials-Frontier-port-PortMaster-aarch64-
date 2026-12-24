/* Built as lib/liblog.so (SONAME liblog.so): Android's log, to stderr (RB2_LOGCAT=0 silences it). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
static int on(void) { static int v = -1; if (v < 0) { const char *e = getenv("RB2_LOGCAT"); v = !(e && *e == '0'); } return v; }
int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap)
{
    if (!on()) return 0;
    fprintf(stderr, "[log %d] %s: ", prio, tag ? tag : "");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    return 0;
}
int __android_log_print(int prio, const char *tag, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt); int r = __android_log_vprint(prio, tag, fmt, ap); va_end(ap); return r;
}
int __android_log_write(int prio, const char *tag, const char *msg) { return __android_log_print(prio, tag, "%s", msg); }
void __android_log_assert(const char *cond, const char *tag, const char *fmt, ...)
{
    fprintf(stderr, "[assert] %s: %s\n", tag ? tag : "", cond ? cond : ""); abort();
}
