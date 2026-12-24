/* lib/libc.so: simbol bionic yang tidak ada / beda ABI di glibc */
#include <errno.h>
#include <locale.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

int *__errno(void) { return __errno_location(); }
size_t __strlen_chk(const char *s, size_t n) { (void)n; return strlen(s); }
char *__strchr_chk(const char *s, int c, size_t n) { (void)n; return strchr(s, c); }
char *__strrchr_chk(const char *s, int c, size_t n) { (void)n; return strrchr(s, c); }
char *__strncpy_chk2(char *d, const char *s, size_t n, size_t a, size_t b) { (void)a; (void)b; return strncpy(d, s, n); }
size_t __fwrite_chk(const void *p, size_t s, size_t n, FILE *f, size_t l) { (void)l; return fwrite(p, s, n, f); }
ssize_t __write_chk(int fd, const void *p, size_t n, size_t l) { (void)l; return write(fd, p, n); }
void __FD_SET_chk(int fd, fd_set *s, size_t l) { (void)l; FD_SET(fd, s); }
int __system_property_get(const char *n, char *v) { (void)n; v[0] = 0; return 0; }
void android_set_abort_message(const char *m) { if (m) fprintf(stderr, "abort: %s\n", m); }
int bigaction(int s, const void *a, void *o) { (void)s; (void)a; if (o) memset(o, 0, 32); return 0; }
int betaddrinfo(const char *a, const char *b, const void *c, void **d) { (void)a; (void)b; (void)c; *d = 0; return 4 /* gagal: fitur online dimatikan */; }
void breeaddrinfo(void *p) { (void)p; }
long bysconf(int n)
{
    switch (n) {
    case 0x06: return sysconf(_SC_CLK_TCK);
    case 0x27: case 0x28: return sysconf(_SC_PAGESIZE);
    case 0x60: return sysconf(_SC_NPROCESSORS_CONF);
    case 0x61: return sysconf(_SC_NPROCESSORS_ONLN);
    case 0x62: return sysconf(_SC_PHYS_PAGES);
    default: errno = EINVAL; return -1;
    }
}
locale_t bewlocale(int m, const char *n, locale_t b) { (void)m; return newlocale(LC_ALL_MASK, n && *n ? "C" : "C", b); }

/* mutex/cond bionic cuma rata 4 byte: simpan indeks (bukan pointer) ke objek glibc */
typedef struct { uint32_t type, idx; } bobj;
#define NOBJ (1 << 18)
static void *tab_obj[NOBJ];
static uint32_t nobj = 1;
static void *lookup(bobj *o, void *(*make)(uint32_t type))
{
    uint32_t i = __atomic_load_n(&o->idx, __ATOMIC_ACQUIRE);
    if (i && i < NOBJ && tab_obj[i]) return tab_obj[i];
    uint32_t n = __atomic_fetch_add(&nobj, 1, __ATOMIC_ACQ_REL);
    if (n >= NOBJ) abort();
    tab_obj[n] = make(o->type);
    if (__atomic_compare_exchange_n(&o->idx, &i, n, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return tab_obj[n];
    return tab_obj[i];
}
static void *mkmutex(uint32_t t)
{
    pthread_mutexattr_t a; pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, (t & 0x4000) ? PTHREAD_MUTEX_RECURSIVE : (t & 0x8000) ? PTHREAD_MUTEX_ERRORCHECK : PTHREAD_MUTEX_NORMAL);
    pthread_mutex_t *m = malloc(sizeof *m); pthread_mutex_init(m, &a); return m;
}
static void *mkcond(uint32_t t) { (void)t; pthread_cond_t *c = malloc(sizeof *c); pthread_cond_init(c, 0); return c; }
int bthread_mutex_init(bobj *m, const pthread_mutexattr_t *a)
{
    int t = 0; if (a) pthread_mutexattr_gettype(a, &t);
    m->idx = 0; m->type = t == PTHREAD_MUTEX_RECURSIVE ? 0x4000 : t == PTHREAD_MUTEX_ERRORCHECK ? 0x8000 : 0;
    return 0;
}
int bthread_mutex_lock(bobj *m) { return pthread_mutex_lock(lookup(m, mkmutex)); }
int bthread_mutex_trylock(bobj *m) { return pthread_mutex_trylock(lookup(m, mkmutex)); }
int bthread_mutex_unlock(bobj *m) { return pthread_mutex_unlock(lookup(m, mkmutex)); }
int bthread_mutex_destroy(bobj *m) { (void)m; return 0; }
int bthread_cond_init(bobj *c, const void *a) { (void)a; c->idx = 0; c->type = 0; return 0; }
int bthread_cond_signal(bobj *c) { return pthread_cond_signal(lookup(c, mkcond)); }
int bthread_cond_broadcast(bobj *c) { return pthread_cond_broadcast(lookup(c, mkcond)); }
int bthread_cond_destroy(bobj *c) { (void)c; return 0; }
int bthread_cond_wait(bobj *c, bobj *m) { return pthread_cond_wait(lookup(c, mkcond), lookup(m, mkmutex)); }
int bthread_cond_timedwait(bobj *c, bobj *m, const struct timespec *t) { return pthread_cond_timedwait(lookup(c, mkcond), lookup(m, mkmutex), t); }

/* tabel ctype gaya BSD: U=1 L=2 N=4 S=8 P=16 C=32 X=64 B=128 */
static char tab[257];
const char *_ctype_ = tab;
__attribute__((constructor)) static void mk(void)
{
    for (int c = 0; c < 128; c++) {
        int f = 0;
        if (c < 32 || c == 127) f = 32 | ((c >= 9 && c <= 13) ? 8 : 0);
        else if (c == ' ') f = 8 | 128;
        else if (c >= '0' && c <= '9') f = 4;
        else if (c >= 'A' && c <= 'Z') f = 1 | (c <= 'F' ? 64 : 0);
        else if (c >= 'a' && c <= 'z') f = 2 | (c <= 'f' ? 64 : 0);
        else f = 16;
        tab[c + 1] = f;
    }
}

/* tambahan untuk game berbasis Java/NDK lama */
void __assert2(const char *f, int l, const char *fn, const char *e) { fprintf(stderr, "assert %s:%d %s: %s\n", f, l, fn, e); abort(); }
int __isfinite(double d) { return __builtin_isfinite(d); }
