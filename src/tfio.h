/* input, suara, kursor */
static SDL_GameController *pad;
static int W = 640, H = 480;
static float joyx, joyy;
/* ---- suara: SFX dari thread game (22050 mono) + musik MP3 lewat SDL_mixer ---- */
#define RING (1 << 12)
static Sint16 ring[RING];
static unsigned rd, wr;
static int audio_ok;
static void mix_sfx(void *u, Uint8 *out, int len)
{
    (void)u; Sint16 *o = (Sint16 *)out;
    for (int i = 0; i < len / 4; i++) {
        unsigned r = __atomic_load_n(&rd, __ATOMIC_RELAXED);
        if (r == __atomic_load_n(&wr, __ATOMIC_ACQUIRE)) break;
        int s = ring[r % RING]; __atomic_store_n(&rd, r + 1, __ATOMIC_RELEASE);
        for (int c = 0; c < 2; c++) { int v = o[i * 2 + c] + s; o[i * 2 + c] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
    }
}
CB(j_write)
{
    (void)s; (void)u; jsize n = (*e)->GetArrayLength(e, a[0].l); Sint16 *p = (*e)->GetShortArrayElements(e, a[0].l, 0);
    for (jsize i = 0; i < n; i++) {
        while (wr - __atomic_load_n(&rd, __ATOMIC_ACQUIRE) >= RING / 2) SDL_Delay(3);
        int v = p[i] * 9 / 2; /* Java asli menguatkan 4,5x */
        ring[wr % RING] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
#ifdef TF_TEST
        { static int loud; if (p[i] && ++loud == 1000) fprintf(stderr, "[tf] sfx: ada data suara\n"); }
#endif
        __atomic_store_n(&wr, wr + 1, __ATOMIC_RELEASE);
    }
    (*e)->ReleaseShortArrayElements(e, a[0].l, p, JNI_ABORT); return fj_v();
}
static void (*sfx_run)(JNIEnv *, jobject);
/* seperti SFXPlayer$1.run di Java: runNative() hanya satu putaran, jadi dipanggil terus */
static int sfx_thread(void *u)
{
    (void)u; JNIEnv *env = fj_env(); jobject o = fj_new_by_name(PKG_ "SFXPlayer", NULL, NULL);
    for (;;) { unsigned before = wr; sfx_run(env, o); if (wr == before) SDL_Delay(5); }
    return 0;
}
CB(j_sfxinit)
{
    UNUSED sfx_run = fj_native(PKG_ "SFXPlayer", "runNative", "()V");
    fprintf(stderr, "[tf] sfx: audio=%d runNative=%s\n", audio_ok, sfx_run ? "ada" : "tidak ada");
    if (audio_ok && sfx_run) SDL_DetachThread(SDL_CreateThread(sfx_thread, "sfx", NULL));
    return fj_v();
}
static Mix_Music *music; static void *music_buf; static float music_vol = 1;
CB(j_mp3load)
{
    (void)s; (void)u; if (!audio_ok || !a[0].l) return fj_v();
    jsize n = (*e)->GetArrayLength(e, a[0].l);
    if (music) { Mix_HaltMusic(); Mix_FreeMusic(music); music = NULL; } free(music_buf);
    music_buf = malloc(n); (*e)->GetByteArrayRegion(e, a[0].l, 0, n, music_buf);
    music = Mix_LoadMUS_RW(SDL_RWFromConstMem(music_buf, n), 1);
    if (!music) fprintf(stderr, "[tf] musik: %s\n", Mix_GetError());
    return fj_v();
}
CB(j_play) { UNUSED if (music) { Mix_PlayMusic(music, -1); Mix_VolumeMusic(music_vol * MIX_MAX_VOLUME); } return fj_v(); }
CB(j_pause) { UNUSED Mix_PauseMusic(); return fj_v(); }
CB(j_resume) { UNUSED Mix_ResumeMusic(); return fj_v(); }
CB(j_close) { UNUSED Mix_HaltMusic(); return fj_v(); }
CB(j_vol) { (void)e; (void)s; (void)u; music_vol = a[0].f; if (audio_ok) Mix_VolumeMusic(music_vol * MIX_MAX_VOLUME); return fj_v(); }
CB(j_joyx) { UNUSED return fj_f(joyx); }
CB(j_joyy) { UNUSED return fj_f(joyy); }
CB(j_true) { UNUSED return fj_z(1); }
static void io_callbacks(void)
{
    FJ_METHOD(PKG_ "CustomNativeActivity", "getWindowFocus", "()Z", j_true);
    const char *sp = PKG_ "SFXPlayer", *mp = PKG_ "CustomMediaPlayer", *na = PKG_ "CustomNativeActivity";
    FJ_STATIC(sp, "init", "(I)V", j_sfxinit); FJ_STATIC(sp, "writeOutput", "([S)V", j_write);
    FJ_STATIC(mp, "createMp3FromMemory", "([B)V", j_mp3load); FJ_STATIC(mp, "playMp3", "()V", j_play);
    FJ_STATIC(mp, "pause", "()V", j_pause); FJ_STATIC(mp, "resume", "()V", j_resume);
    FJ_STATIC(mp, "close", "()V", j_close); FJ_STATIC(mp, "setVolume", "(F)V", j_vol);
    FJ_METHOD(na, "getLeftJoystickX", "()F", j_joyx); FJ_METHOD(na, "getLeftJoystickY", "()F", j_joyy);
    FJ_STATIC(na, "getLeftJoystickX", "()F", j_joyx); FJ_STATIC(na, "getLeftJoystickY", "()F", j_joyy);
}
/* ---- input ---- */
static void (*touch)(JNIEnv *, jobject, jint, jfloat, jfloat, jint, jint);
static void (*kdown)(JNIEnv *, jobject, jint), (*kup)(JNIEnv *, jobject, jint);
static void (*backdown)(JNIEnv *, jobject), (*backup)(JNIEnv *, jobject);
static float cx = 320, cy = 240; static Uint32 cursor_until; static int held, quit;
static void click(int down)
{
    if (touch && down != held) touch(fj_env(), g_act, down ? 0 : 2, cx, cy, 0, 1);
    held = down;
}
static void button(int b, int down)
{
    static const int map[] = { [SDL_CONTROLLER_BUTTON_A] = 96, [SDL_CONTROLLER_BUTTON_B] = 97, [SDL_CONTROLLER_BUTTON_X] = 99,
        
        [SDL_CONTROLLER_BUTTON_LEFTSTICK] = 106,  [SDL_CONTROLLER_BUTTON_DPAD_UP] = 19,
        [SDL_CONTROLLER_BUTTON_DPAD_DOWN] = 20 };
    if (down && pad && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) && b == SDL_CONTROLLER_BUTTON_START) quit = 1;
    /* R3 selalu klik; A klik selama kursor masih tampil */
    static int a_click;
    if (b == SDL_CONTROLLER_BUTTON_RIGHTSTICK) { cursor_until = SDL_GetTicks() + 4000; click(down); return; }
    if (b == SDL_CONTROLLER_BUTTON_A && ((down && SDL_GetTicks() < cursor_until) || (!down && a_click))) { a_click = down; cursor_until = SDL_GetTicks() + 4000; click(down); return; }
    if (b == SDL_CONTROLLER_BUTTON_BACK) { if (backdown && backup) (down ? backdown : backup)(fj_env(), g_act); return; }
    if (b >= 0 && b < (int)(sizeof map / sizeof *map) && map[b] && kdown && kup) (down ? kdown : kup)(fj_env(), g_act, map[b]);
}
static void input(float dt)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) quit = 1;
        else if (e.type == SDL_CONTROLLERDEVICEADDED && !pad) pad = SDL_GameControllerOpen(e.cdevice.which);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) button(e.cbutton.button, e.type == SDL_CONTROLLERBUTTONDOWN);
    }
    if (!pad) return;
    /* enam tombol di layar (posisi dari screenshot device 640x480), tiap tombol punya pointer sendiri */
    #define BTN(b) SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_##b)
    int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    int want[6] = {
        lx < -12000 || BTN(DPAD_LEFT) || BTN(LEFTSHOULDER),                        /* miring kiri */
        lx > 12000 || BTN(DPAD_RIGHT) || BTN(RIGHTSHOULDER),                       /* miring kanan */
        SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000,   /* L2: panah kiri */
        SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000,   /* R2: panah kanan */
        BTN(START) && !BTN(BACK),                                                  /* pause, kiri atas */
        BTN(Y) };                                                                  /* panah balik, kanan atas */
    static const float bx[6] = { 0.094f, 0.245f, 0.775f, 0.910f, 0.060f, 0.920f };
    static const float by[6] = { 0.865f, 0.865f, 0.865f, 0.865f, 0.073f, 0.078f };
    static int on[6];
    for (int i = 0; touch && i < 6; i++) if (want[i] != on[i]) {
        on[i] = want[i];
        int n = on[i] ? 0 : 1;
        for (int k = 0; k < 6; k++) n += on[k];
        touch(fj_env(), g_act, on[i] ? 0 : 2, W * bx[i], H * by[i], i + 1, n);
    }
    joyx = joyy = 0; /* kemiringan sudah lewat tombol layar, jangan dobel */
    float x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f, y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
    if (SDL_fabsf(x) < 0.2f) x = 0;
    if (SDL_fabsf(y) < 0.2f) y = 0;
    if (x || y) {
        cx += x * SDL_fabsf(x) * H * 0.9f * dt; cy += y * SDL_fabsf(y) * H * 0.9f * dt;
        cx = cx < 0 ? 0 : cx > W - 1 ? W - 1 : cx; cy = cy < 0 ? 0 : cy > H - 1 ? H - 1 : cy;
        cursor_until = SDL_GetTicks() + 4000;
        if (held && touch) touch(fj_env(), g_act, 1, cx, cy, 0, 1);
    }
}
/* kotak kursor digambar dengan scissor+clear supaya state shader game tidak tersentuh */
static void draw_cursor(void)
{
    if (SDL_GetTicks() >= cursor_until) return;
    static void (*en)(unsigned), (*dis)(unsigned), (*sc)(int, int, int, int), (*cc)(float, float, float, float), (*cl)(unsigned), (*gf)(unsigned, float *);
    static unsigned char (*is)(unsigned);
    if (!en) { en = dlsym(RTLD_DEFAULT, "glEnable"); dis = dlsym(RTLD_DEFAULT, "glDisable"); sc = dlsym(RTLD_DEFAULT, "glScissor");
        cc = dlsym(RTLD_DEFAULT, "glClearColor"); cl = dlsym(RTLD_DEFAULT, "glClear"); gf = dlsym(RTLD_DEFAULT, "glGetFloatv"); is = dlsym(RTLD_DEFAULT, "glIsEnabled"); }
    float old[4], box[4]; int was = is(0x0C11); gf(0x0C22, old); gf(0x0C10, box);
    en(0x0C11);
    for (int k = 0; k < 2; k++) {
        int r = k ? 4 : 7; cc(!!k, !!k, !!k, 1); sc((int)cx - r, H - (int)cy - r, r * 2, r * 2); cl(0x4000);
    }
    sc(box[0], box[1], box[2], box[3]); cc(old[0], old[1], old[2], old[3]); if (!was) dis(0x0C11);
}
