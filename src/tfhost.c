#define _GNU_SOURCE
#include <SDL.h>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "fakejni.h"
#include <SDL_mixer.h>
char __sF[3 * 152] __attribute__((aligned(16)));
__attribute__((used)) __thread char tb_tls_pad[64];
/* buang versi simbol bionic, dan ganti nama import yang ABI-nya beda (diganti lib/libc.so) */
static const char *renames[] = {
    "pthread_mutex_init", "pthread_mutex_lock", "pthread_mutex_unlock", "pthread_mutex_trylock",
    "pthread_mutex_destroy", "pthread_cond_init", "pthread_cond_signal", "pthread_cond_broadcast", "pthread_cond_destroy", "pthread_cond_wait", "pthread_cond_timedwait", "setjmp", "longjmp",
    "siglongjmp", "sigaction", "getaddrinfo", "freeaddrinfo", "sysconf", "newlocale", NULL };
/* bionic melewati entri 0 di init_array/fini_array, glibc tidak: pangkas entri kosong di ekor */
static void trim(unsigned char *m, Elf64_Phdr *ph, int n, Elf64_Dyn *dyn)
{
    Elf64_Rela *rel = 0; size_t relsz = 0;
    #define OFF(va) ({ unsigned char *r = 0; for (int i = 0; i < n; i++) if (ph[i].p_type == PT_LOAD && (va) >= ph[i].p_vaddr && (va) < ph[i].p_vaddr + ph[i].p_filesz) r = m + ph[i].p_offset + ((va) - ph[i].p_vaddr); r; })
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_RELA) rel = (Elf64_Rela *)OFF(d->d_un.d_ptr);
        if (d->d_tag == DT_RELASZ) relsz = d->d_un.d_val;
    }
    static const long pairs[2][2] = { { DT_INIT_ARRAY, DT_INIT_ARRAYSZ }, { DT_FINI_ARRAY, DT_FINI_ARRAYSZ } };
    for (int p = 0; p < 2; p++) {
        Elf64_Addr a = 0; Elf64_Dyn *sz = 0;
        for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) { if (d->d_tag == pairs[p][0]) a = d->d_un.d_ptr; if (d->d_tag == pairs[p][1]) sz = d; }
        if (!a || !sz) continue;
        while (sz->d_un.d_val >= 8) {
            Elf64_Addr slot = a + sz->d_un.d_val - 8; unsigned char *f = OFF(slot);
            uint64_t v = f ? *(uint64_t *)f : 0; int used = v != 0 && v != ~0ull;
            for (size_t k = 0; k < relsz / sizeof *rel; k++) if (rel[k].r_offset == slot) { used = ELF64_R_TYPE(rel[k].r_info) != 1027 || (rel[k].r_addend != 0 && rel[k].r_addend != -1); break; }
            if (used) break;
            sz->d_un.d_val -= 8;
        }
    }
}
static int patch_lib(const char *path)
{
    int fd = open(path, O_RDWR); if (fd < 0) { perror(path); return -1; }
    off_t sz = lseek(fd, 0, SEEK_END);
    unsigned char *m = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { close(fd); return -1; }
    Elf64_Ehdr *eh = (Elf64_Ehdr *)m;
    Elf64_Shdr *sh = (Elf64_Shdr *)(m + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) if (sh[i].sh_type == SHT_DYNSYM) {
        Elf64_Sym *s = (Elf64_Sym *)(m + sh[i].sh_offset);
        char *str = (char *)m + sh[sh[i].sh_link].sh_offset;
        for (size_t k = 0; k < sh[i].sh_size / sizeof *s; k++) {
            if (s[k].st_shndx != SHN_UNDEF) continue;
            char *n = str + s[k].st_name;
            if (s[k].st_name && n[-1]) continue; /* string dipakai bersama simbol lain: jangan diubah */
            for (int r = 0; renames[r]; r++) if (!strcmp(n, renames[r])) { n[0] = 'b'; break; }
        }
    }
    Elf64_Phdr *ph = (Elf64_Phdr *)(m + eh->e_phoff);
    for (int i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_DYNAMIC) trim(m, ph, eh->e_phnum, (Elf64_Dyn *)(m + ph[i].p_offset));
    for (int i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_DYNAMIC)
        for (Elf64_Dyn *d = (Elf64_Dyn *)(m + ph[i].p_offset); d->d_tag != DT_NULL; d++)
            if (d->d_tag == DT_VERNEED || d->d_tag == DT_VERNEEDNUM || d->d_tag == DT_VERSYM ||
                d->d_tag == DT_VERDEF || d->d_tag == DT_VERDEFNUM) { d->d_tag = DT_DEBUG; d->d_un.d_val = 0; }
    munmap(m, sz); close(fd); return 0;
}
static void *load(const char *dir, const char *sub, const char *name, int patch)
{
    char p[PATH_MAX + 80]; snprintf(p, sizeof p, "%s/%s/%s", dir, sub, name);
    if (patch && patch_lib(p)) return NULL;
    void *h = dlopen(p, RTLD_NOW | RTLD_GLOBAL);
    if (!h) { const char *e = dlerror(); write(2, "[tb] gagal load ", 16); write(2, name, strlen(name)); write(2, ": ", 2); if (e) write(2, e, strlen(e)); write(2, "\n", 1); return NULL; }
    return h;
}
#define PKG "com/ubisoft/redlynx/trialsgo/"
static void *nat(const char *cls, const char *n, const char *sig)
{
    void *f = fj_native(cls, n, sig);
    if (!f) fprintf(stderr, "[tf] native tidak terdaftar: %s.%s%s\n", cls, n, sig);
    return f;
}
#define PKG_ "com/ubisoft/redlynx/trialsgo/"
static char gamedir[PATH_MAX], savedir[PATH_MAX + 16];
static jobject g_act;
#define CB(n) static jvalue n(JNIEnv *e, jobject s, const jvalue *a, void *u)
#define UNUSED (void)e; (void)s; (void)a; (void)u;
static jvalue str(JNIEnv *e, const char *v) { return fj_l((*e)->NewStringUTF(e, v)); }
CB(j_act) { UNUSED return fj_l(g_act); }
static const char *fpath(jobject o) { const char *p = o ? fj_data(o) : NULL; return p ? p : savedir; }
static jobject mkfile(const char *p) { return fj_new_by_name("java/io/File", strdup(p), free); }
CB(j_savefile) { UNUSED return fj_l(mkfile(savedir)); }
CB(j_savepath) { UNUSED return str(e, savedir); }
CB(j_getpath) { (void)a; (void)u; return str(e, fpath(s)); }
CB(j_newfile) { (void)u; const char *p = a[0].l ? (*e)->GetStringUTFChars(e, a[0].l, 0) : NULL; if (p) fj_set_data(s, strdup(p), free); return fj_v(); }
CB(j_exists) { (void)e; (void)a; (void)u; return fj_z(access(fpath(s), F_OK) == 0); }
CB(j_list)
{
    (void)a; (void)u;
    DIR *d = opendir(fpath(s)); if (!d) return fj_l(NULL);
    char *names[512]; int n = 0; struct dirent *de;
    while (n < 512 && (de = readdir(d))) if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) names[n++] = strdup(de->d_name);
    closedir(d);
    jobjectArray arr = (*e)->NewObjectArray(e, n, (*e)->FindClass(e, "java/io/File"), NULL);
    for (int i = 0; i < n; i++) { char p[PATH_MAX]; snprintf(p, sizeof p, "%s/%s", fpath(s), names[i]); (*e)->SetObjectArrayElement(e, arr, i, mkfile(p)); free(names[i]); }
    return fj_l(arr);
}
CB(j_newstring)
{
    (void)s; (void)u;
    jsize n = (*e)->GetArrayLength(e, a[0].l); char *b = calloc(1, n + 1);
    (*e)->GetByteArrayRegion(e, a[0].l, 0, n, (jbyte *)b);
    jobject r = (*e)->NewStringUTF(e, b); free(b); return fj_l(r);
}
CB(j_charset) { UNUSED return fj_l(fj_new_by_name("java/nio/charset/Charset", NULL, NULL)); }
CB(j_lang) { UNUSED return str(e, "en"); }
CB(j_country) { UNUSED return str(e, "US"); }
CB(j_version) { UNUSED return str(e, "7.9.4"); }
#include "tftext.h"
static int text_w, text_h;
CB(j_textview)
{
    (void)s; (void)u;
    const char *t = a[5].l ? (*e)->GetStringUTFChars(e, a[5].l, 0) : "";
    int w = a[2].i > 0 ? a[2].i : 1;
    unsigned char *img = text_render(t, a[0].f * 50.0f, w, a[3].i, (unsigned)a[4].i, a[1].i, &text_h);
    text_w = w;
    jbyteArray r = (*e)->NewByteArray(e, w * text_h * 4);
    (*e)->SetByteArrayRegion(e, r, 0, w * text_h * 4, (jbyte *)img); free(img); return fj_l(r);
}
CB(j_texval)
{
    UNUSED jintArray r = (*e)->NewIntArray(e, 2); jint v[2] = { text_w, text_h };
    (*e)->SetIntArrayRegion(e, r, 0, 2, v); return fj_l(r);
}
CB(j_textw)
{
    (void)s; (void)u; const unsigned char *t = (const void *)(a[0].l ? (*e)->GetStringUTFChars(e, a[0].l, 0) : "");
    return fj_f(font_ok ? line_w(t, t + strlen((const char *)t), stbtt_ScaleForMappingEmToPixels(&font, a[1].f * 50.0f)) : 0);
}
CB(j_texth)
{
    (void)s; (void)u; int h = 0; const char *t = a[2].l ? (*e)->GetStringUTFChars(e, a[2].l, 0) : "";
    free(text_render(t, a[0].f * 50.0f, a[1].f >= 1 ? (int)a[1].f : 1, 0, 0, 0, &h)); return fj_f(h);
}
CB(j_isfile) { (void)e; (void)a; (void)u; struct stat st; return fj_z(!stat(fpath(s), &st) && S_ISREG(st.st_mode)); }
CB(j_uid) { UNUSED return str(e, "handheld-offline"); }
CB(j_getname) { (void)a; (void)u; const char *p = fpath(s), *b = strrchr(p, '/'); return str(e, b ? b + 1 : p); }
CB(j_endswith)
{
    (void)u; const char *x = (*e)->GetStringUTFChars(e, s, 0), *y = a[0].l ? (*e)->GetStringUTFChars(e, a[0].l, 0) : "";
    size_t n = strlen(x), m = strlen(y); return fj_z(n >= m && !strcmp(x + n - m, y));
}
#include "tfio.h"
static void java_side(void)
{
    io_callbacks();
    FJ_METHOD("java/io/File", "getName", "()Ljava/lang/String;", j_getname);
    FJ_METHOD("java/lang/String", "endsWith", "(Ljava/lang/String;)Z", j_endswith);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getUniqueIdentifier", "()Ljava/lang/String;", j_uid);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getDeviceLanguage", "(Z)Ljava/lang/String;", j_lang);
    font_load("apk/assets/fonts/ProximaNovaAltExCn-Bold.ttf");
    FJ_METHOD(PKG_ "CustomNativeActivity", "createTextView", "(FIIIILjava/lang/String;)[B", j_textview);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getlastTextureValue", "()[I", j_texval);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getTextWidth", "(Ljava/lang/String;F)F", j_textw);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getTextHeight", "(FFLjava/lang/String;)F", j_texth);
    FJ_METHOD("java/io/File", "isFile", "()Z", j_isfile);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getUniqueIdentifier", "()Ljava/lang/String;", j_uid);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getDeviceLanguage", "(Z)Ljava/lang/String;", j_lang);
    static const char *cls[] = { PKG_ "CustomNativeActivity", "android/app/NativeActivity", "android/content/Context", "android/app/Activity" };
    for (int i = 0; i < 4; i++) {
        FJ_STATIC(cls[i], "getNativeActivity", "()L" PKG_ "CustomNativeActivity;", j_act);
        const char *dirs[] = { "getCacheDir", "getFilesDir" };
        for (int k = 0; k < 2; k++) FJ_METHOD(cls[i], dirs[k], "()Ljava/io/File;", j_savefile);
        FJ_METHOD(cls[i], "getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;", j_savefile);
        FJ_METHOD(cls[i], "getExternalCacheDir", "()Ljava/io/File;", j_savefile);
    }
    FJ_METHOD("java/io/File", "getPath", "()Ljava/lang/String;", j_getpath);
    FJ_METHOD("java/io/File", "getAbsolutePath", "()Ljava/lang/String;", j_getpath);
    FJ_METHOD("java/io/File", "<init>", "(Ljava/lang/String;)V", j_newfile);
    FJ_METHOD("java/io/File", "exists", "()Z", j_exists);
    FJ_METHOD("java/io/File", "listFiles", "()[Ljava/io/File;", j_list);
    FJ_METHOD("java/lang/String", "<init>", "([BLjava/nio/charset/Charset;)V", j_newstring);
    FJ_STATIC("java/nio/charset/Charset", "forName", "(Ljava/lang/String;)Ljava/nio/charset/Charset;", j_charset);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getExtractedDataPath", "()Ljava/lang/String;", j_savepath);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getManifestVersionName", "()Ljava/lang/String;", j_version);
    FJ_METHOD(PKG_ "CustomNativeActivity", "getManifestVersionName", "()Ljava/lang/String;", j_version);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getDeviceLanguage", "()Ljava/lang/String;", j_lang);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getDeviceCountry", "()Ljava/lang/String;", j_country);
    FJ_STATIC(PKG_ "CustomNativeActivity", "getDeviceGameVersion", "()Ljava/lang/String;", j_version);
}
#ifdef TF_TEST
static void shot(const char *p, int w, int h)
{
    void (*rp)(int, int, int, int, unsigned, unsigned, void *) = dlsym(RTLD_DEFAULT, "glReadPixels");
    if (!rp) rp = SDL_GL_GetProcAddress("glReadPixels");
    unsigned char *b = malloc((size_t)w * h * 4); rp(0, 0, w, h, 0x1908, 0x1401, b);
    FILE *f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) for (int x = 0; x < w; x++) fwrite(b + (y * (size_t)w + x) * 4, 1, 3, f);
    fclose(f); free(b);
}
#endif
#ifdef TF_TEST
/* mode tes tanpa layar: EGL surfaceless + pbuffer */
static int pbuffer(int w, int h)
{
    void *l = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL); if (!l) return -1;
    void *(*gpd)(unsigned, void *, const long *) = dlsym(l, "eglGetPlatformDisplay");
    int (*ini)(void *, int *, int *) = dlsym(l, "eglInitialize");
    int (*cc)(void *, const int *, void **, int, int *) = dlsym(l, "eglChooseConfig");
    void *(*cps)(void *, void *, const int *) = dlsym(l, "eglCreatePbufferSurface");
    void *(*ctx)(void *, void *, void *, const int *) = dlsym(l, "eglCreateContext");
    int (*mc)(void *, void *, void *, void *) = dlsym(l, "eglMakeCurrent");
    void *d = gpd(0x31DD, 0, 0); if (!d || !ini(d, 0, 0)) return -2;
    int ca[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3025, 24, 0x3038 };
    void *cfg; int n = 0; int r = cc(d, ca, &cfg, 1, &n); if (!r || !n) { int (*ge)(void) = dlsym(l, "eglGetError"); int (*ga)(void *, void **, int, int *) = dlsym(l, "eglGetConfigs"); int t = 0; ga(d, 0, 0, &t); { int (*gca)(void *, void *, int, int *) = dlsym(l, "eglGetConfigAttrib"); void *all[200]; int m = 0; ga(d, all, 200, &m); unsigned st = 0, rt = 0; for (int i = 0; i < m; i++) { int v; gca(d, all[i], 0x3033, &v); st |= v; gca(d, all[i], 0x3040, &v); rt |= v; } fprintf(stderr, "[tf] surface=0x%x renderable=0x%x\n", st, rt); } fprintf(stderr, "[tf] cfg r=%d n=%d err=0x%x total=%d\n", r, n, ge(), t); return -3; }
    int sa[] = { 0x3057, w, 0x3056, h, 0x3038 }, xa[] = { 0x3038 };
    { int (*ba)(unsigned) = dlsym(l, "eglBindAPI"); ba(0x30A2); }
    void *sf = cps(d, cfg, sa), *c = ctx(d, cfg, 0, xa);
    return sf && c && mc(d, sf, sf, c) ? 0 : -4;
}
#endif
static void *first(const char *a, const char *b, const char *c)
{
    void *h = dlopen(a, RTLD_NOW | RTLD_GLOBAL);
    if (!h && b) h = dlopen(b, RTLD_NOW | RTLD_GLOBAL);
    if (!h && c) h = dlopen(c, RTLD_NOW | RTLD_GLOBAL);
    if (!h) fprintf(stderr, "[tf] library sistem tidak ada: %s (%s)\n", a, dlerror());
    return h;
}
int main(int argc, char **argv)
{
    setvbuf(stderr, NULL, _IOLBF, 0);
    if (chdir(argc > 1 ? argv[1] : ".")) { perror("gamedir"); return 1; }
    int pb = 0;
#ifdef TF_TEST
    pb = getenv("TF_PBUFFER") != NULL;
#endif
    if (SDL_Init((pb ? 0 : SDL_INIT_VIDEO) | SDL_INIT_GAMECONTROLLER)) { fprintf(stderr, "[tf] SDL: %s\n", SDL_GetError()); return 1; }
    audio_ok = !SDL_InitSubSystem(SDL_INIT_AUDIO) && !Mix_OpenAudio(22050, AUDIO_S16SYS, 2, 1024);
    if (audio_ok) Mix_SetPostMix(mix_sfx, NULL);
    fprintf(stderr, "[tf] audio: %s\n", audio_ok ? SDL_GetCurrentAudioDriver() : SDL_GetError());
    SDL_Window *win = NULL;
    if (pb) {
#ifdef TF_TEST
        if (pbuffer(W, H)) return 1;
#endif
    } else {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        for (int depth = 24; depth >= 16 && !win; depth -= 8) {
            SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, depth);
            win = SDL_CreateWindow("tf", 0, 0, W, H, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP);
            if (win && !SDL_GL_CreateContext(win)) { SDL_DestroyWindow(win); win = NULL; }
        }
        if (!win) { fprintf(stderr, "[tf] GL: %s\n", SDL_GetError()); return 1; }
        SDL_GL_GetDrawableSize(win, &W, &H); SDL_ShowCursor(0);
    }
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++) if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
    first("libm.so.6", NULL, NULL); first("libz.so.1", NULL, NULL); first("libstdc++.so.6", NULL, NULL);
#ifndef TF_TEST
    first("libEGL.so.1", "libEGL.so", "/usr/lib/libEGL.so");
    if (!first("libGLESv2.so.2", "libGLESv2.so", "/usr/lib/libGLESv2.so")) return 2;
#endif
    static const char *shims[] = { "libc.so", "libm.so", "libdl.so", "liblog.so", "libandroid.so", "libEGL.so", "libGLESv2.so", "libstdc++.so", "libz.so" };
    for (unsigned i = 0; i < sizeof shims / sizeof *shims; i++) if (!load(".", "lib", shims[i], 0)) return 2;
    fj_init();
    static const char *libs[] = { "libstlport_shared.so", "libtgoeal.so", "libubiservices.so", "libTrialsGo.so" };
    void *h = NULL;
    for (int i = 0; i < 4; i++) if (!(h = load(".", "gamelib", libs[i], 1))) return 2;
    jint (*onload)(JavaVM *, void *) = dlsym(h, "JNI_OnLoad"); onload(fj_vm(), NULL);
    JNIEnv *env = fj_env();
    jobject act = fj_new_by_name(PKG "CustomNativeActivity", NULL, NULL), ren = fj_new_by_name(PKG "GL2View$Renderer", NULL, NULL);
    jobject am = fj_new_by_name("android/content/res/AssetManager", NULL, NULL);
    g_act = act;
    if (!realpath(".", gamedir)) return 1;
    snprintf(savedir, sizeof savedir, "%s/save", gamedir); mkdir(savedir, 0755);
    java_side();
    void (*mai)(JNIEnv *, jobject, jobject) = dlsym(h, "Java_ubisoft_mobile_mobileAuth_MobileAuth_MobileAuthInit");
    void (*ia)(JNIEnv *, jobject, jobject, jobject) = dlsym(h, "Java_com_ubisoft_redlynx_trialsgo_CustomNativeActivity_initActiviy");
    if (!ia) { fprintf(stderr, "[tf] versi APK tidak cocok\n"); return 3; }
    if (mai) mai(env, act, act);
    ia(env, act, act, am);
    void (*init)(JNIEnv *, jobject) = nat(PKG "GL2View$Renderer", "init", "()V");
    void (*resize)(JNIEnv *, jobject, jint, jint, jint, jint) = nat(PKG "GL2View$Renderer", "resize", "(IIII)V");
    void (*update)(JNIEnv *, jobject) = nat(PKG "GL2View$Renderer", "update", "()V");
    void (*render)(JNIEnv *, jobject) = nat(PKG "GL2View$Renderer", "render", "()V");
    if (!init || !resize || !update || !render) return 3;
    touch = nat(PKG "GL2View", "handleInput", "(IFFII)V");
    kdown = fj_native(PKG "CustomNativeActivity", "onControllerDown", "(I)V"); kup = fj_native(PKG "CustomNativeActivity", "onControllerUp", "(I)V");
    backdown = fj_native(PKG "CustomNativeActivity", "onBackKeyDown", "()V"); backup = fj_native(PKG "CustomNativeActivity", "onBackKeyUp", "()V");
    fprintf(stderr, "[tf] tombol controller: %s\n", kdown && kup ? "ada" : "tidak terdaftar");
    cx = W / 2; cy = H / 2;
    init(env, ren);
    resize(env, ren, W, H, 0, 0);
    fprintf(stderr, "[tf] mulai %dx%d\n", W, H);
    Uint32 next = SDL_GetTicks(), last = next;
    for (int f = 1; !quit; f++) {
        Uint32 t = SDL_GetTicks(); float dt = (t - last) / 1000.0f; last = t;
        input(dt > 0.05f ? 0.05f : dt);
        /* seperti onDrawFrame asli: update tetap tiap 22 ms, paling banyak 2 per gambar */
        static Uint32 tick; if (!tick) tick = t;
        int upd = 0; while ((Sint32)(t - tick) >= 0 && upd < 2) { update(env, ren); tick += 22; upd++; }
        if ((Sint32)(t - tick) > 200) tick = t;
#ifdef TF_TEST
        { char m[32]; snprintf(m, sizeof m, ",%d,", f); const char *sh = getenv("TF_SHOTS"); char l[256]; snprintf(l, sizeof l, ",%s,", sh ? sh : ""); if (f < 5 || f % 48 == 0 || strstr(l, m)) render(env, ren); }
#else
        render(env, ren);
#endif
        draw_cursor();
#ifdef TF_TEST
        /* TF_SCRIPT="frame:a:x:y,..." a=0 tekan 1 geser 2 lepas 3 tombol-turun 4 tombol-naik */
        for (const char *p = getenv("TF_SCRIPT"); p; p = strchr(p, ',') ? strchr(p, ',') + 1 : 0) {
            int fr, ac, x, y = 0; if (sscanf(p, "%d:%d:%d:%d", &fr, &ac, &x, &y) >= 3 && fr == f) {
                if (ac < 3) touch(env, act, ac, x, y, 0, 1); else if (kdown) (ac == 3 ? kdown : kup)(env, act, x); }
        }
        for (const char *p = getenv("TF_SHOTS"); p; p = strchr(p, ',') ? strchr(p, ',') + 1 : 0) if (atoi(p) == f) {
            char n[64]; snprintf(n, sizeof n, "shot%05d.ppm", f); shot(n, W, H); fprintf(stderr, "[tf] frame %d\n", f); }
        if (getenv("TF_AUTO")) { /* setujui dialog, lalu tahan panah kanan */
            static Uint32 t0, ls; if (!t0) t0 = SDL_GetTicks(); int el = (SDL_GetTicks() - t0) / 1000; static int gas;
            if (el > 60 && el < 258) { if (f % 14 == 0) touch(env, act, 0, 320, 351, 0, 1); if (f % 14 == 4) touch(env, act, 2, 320, 351, 0, 1); }
            static int cnt; if (!gas && el > 70) { void (*rp)(int,int,int,int,unsigned,unsigned,void*) = dlsym(RTLD_DEFAULT, "glReadPixels"); unsigned char px[4] = {0}; if (f % 48 == 0) { rp(320, H - 351, 1, 1, 0x1908, 0x1401, px); if (px[0] > 200 && px[1] > 170) cnt = 1; else if (cnt && px[0] < 150) cnt = 2; } } static int got; if (cnt == 2 && !got) got = el; if (got && !gas && el >= got + 8) { fprintf(stderr, "[tf] gas t=%d\n", el); gas = 1; ls = SDL_GetTicks() - 5000; } 
            if (gas) { static Uint32 pt; static int dn; if (SDL_GetTicks() - pt > (dn ? 12000u : 2000u)) { pt = SDL_GetTicks(); dn = !dn; touch(env, act, dn ? 0 : 2, 590, 412, 0, 1); } }
            if (gas && SDL_GetTicks() - ls > 9000) { ls = SDL_GetTicks(); render(env, ren); char nm[64]; snprintf(nm, sizeof nm, "shot%05d.ppm", el); shot(nm, W, H); }
            if (el > 286) quit = 1;
        }
        if (getenv("TF_END") && f >= atoi(getenv("TF_END"))) quit = 1;
#endif
        if (win) SDL_GL_SwapWindow(win);
        next += 16; Uint32 now = SDL_GetTicks(); if (next > now) SDL_Delay(next - now); else next = now;
    }
    fprintf(stderr, "[tf] keluar\n");
    fflush(NULL); _exit(0);
}

/* toko (IAP) tidak ada di handheld: daftar produk dibiarkan kosong, tidak ada yang dianggap terbeli */
void _ZN2mz17IAPManagerAndroid13queryProductsERN2mt5ArrayINS_11IAPItemInfoEEE(void *self, void *items);
void _ZN2mz17IAPManagerAndroid13queryProductsERN2mt5ArrayINS_11IAPItemInfoEEE(void *self, void *items) { (void)self; (void)items; fprintf(stderr, "[tf] toko tidak tersedia\n"); }

/* keychain Android (penyimpanan akun Ubisoft) tidak ada: selalu kosong */
void *keyChainGetValueForKey(const char *k); void *keyChainGetValueForKey(const char *k) { (void)k; return NULL; }
int keyChainSetValueForKey(const char *k, const char *v); int keyChainSetValueForKey(const char *k, const char *v) { (void)k; (void)v; return 0; }
int keyChainRemoveValueForKey(const char *k); int keyChainRemoveValueForKey(const char *k) { (void)k; return 0; }
int ubisoftDeviceUniqueId(char *buf, size_t n); int ubisoftDeviceUniqueId(char *buf, size_t n) { if (n <= 36) return 0; strncpy(buf, "00000000-0000-4000-8000-000000000001", n); return 1; }

#ifdef TF_TEST
/* khusus mode tes (OpenGL desktop): ETC1 dipetakan ke ETC2 yang kompatibel; di GLES asli diteruskan apa adanya */
void glCompressedTexImage2D(unsigned t, int l, unsigned f, int w, int h, int b, int s, const void *d);
void glCompressedTexImage2D(unsigned t, int l, unsigned f, int w, int h, int b, int s, const void *d)
{
    static void (*real)(unsigned, int, unsigned, int, int, int, int, const void *);
    static unsigned (*err)(void); static int n;
    if (!real) { real = dlsym(RTLD_NEXT, "glCompressedTexImage2D"); err = dlsym(RTLD_NEXT, "glGetError"); }
    real(t, l, f == 0x8D64 && getenv("TF_PBUFFER") ? 0x9274 : f, w, h, b, s, d);
    if (n++ < 8) fprintf(stderr, "[tf] tekstur kompres 0x%x %dx%d err=0x%x\n", f, w, h, err());
}
/* khusus mode tes: shader GLES diberi #version supaya diterima OpenGL desktop */
void glShaderSource(unsigned s, int c, const char *const *str, const int *len);
void glShaderSource(unsigned s, int c, const char *const *str, const int *len)
{
    static void (*real)(unsigned, int, const char *const *, const int *);
    if (!real) real = dlsym(RTLD_NEXT, "glShaderSource");
    if (!getenv("TF_PBUFFER") || c > 15) { real(s, c, str, len); return; }
    const char *v[16]; int l[16]; v[0] = "#version 130\n"; l[0] = -1;
    for (int i = 0; i < c; i++) { v[i + 1] = str[i]; l[i + 1] = len ? len[i] : -1; }
    real(s, c + 1, v, l);
}
void glCompileShader(unsigned s);
void glCompileShader(unsigned s)
{
    static void (*real)(unsigned); static void (*iv)(unsigned, unsigned, int *); static void (*lg)(unsigned, int, int *, char *); static int n;
    if (!real) { real = dlsym(RTLD_NEXT, "glCompileShader"); iv = dlsym(RTLD_NEXT, "glGetShaderiv"); lg = dlsym(RTLD_NEXT, "glGetShaderInfoLog"); }
    real(s); int ok = 0; iv(s, 0x8B81, &ok);
    if (!ok && n++ < 3) { char b[300] = ""; lg(s, sizeof b, 0, b); fprintf(stderr, "[tf] shader gagal: %s\n", b); }
}
#endif
