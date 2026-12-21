/* Included after playback. Shared waveOut state is protected by g_audio_lock. */
static void update_focus(int foreground)
{
    if (!voice_is_active()) return;
    if(native_audio_inactive) foreground=0;
    if (!foreground && !g_paused) {
        if (waveOutPause(g_wave) == MMSYSERR_NOERROR) g_paused = 1;
    } else if (foreground && g_paused) {
        if (waveOutRestart(g_wave) == MMSYSERR_NOERROR) g_paused = 0;
    }
}

/* The foreground window may change before the game finishes restoring
 * its device. 4cfb70 calls 4d4a60 to stop/restart both music streams.
 * Gate the polling thread until the native resume returns. Never hold our
 * lock across that call, which takes the game's own sound lock. */
typedef void (__cdecl *NativeAudioFocus)(int);
static NativeAudioFocus native_audio_focus=(NativeAudioFocus)0x4d4a60;
static void __cdecl sync_audio_focus(int active)
{
    if(!(active&255)) {
        audio_lock();
        native_audio_inactive=1;
        update_focus(0);
        audio_unlock();
    }
    native_audio_focus(active);
    if(active&255) {
        DWORD pid=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        audio_lock();
        native_audio_inactive=0;
        update_focus(pid==GetCurrentProcessId());
        audio_unlock();
    }
}

static int install_audio_focus(void)
{
    BYTE *site=(BYTE *)0x4cfb76;
    const BYTE call[]={0xe8,0xe5,0x4e,0,0};
    const BYTE streams[]={0xbe,0x94,0xd5,0x5d,0,0x8b,0x0e};
    DWORD old,ignored;
    if(IsBadReadPtr(site,sizeof call) || memcmp(site,call,sizeof call) ||
       IsBadReadPtr((void *)0x4d4ac2,sizeof streams) ||
       memcmp((void *)0x4d4ac2,streams,sizeof streams) ||
       !VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&old)) return 0;
    *(uint32_t *)(site+1)=(uintptr_t)sync_audio_focus-(uintptr_t)(site+5);
    VirtualProtect(site,5,old,&ignored);
    FlushInstructionCache(GetCurrentProcess(),site,5);
    return 1;
}

/* DirectSound uses hundredths of a dB: 2000*log10(0.8) ~= -194.
 * Ramp down in 100 ms and recover in 500 ms, independent of polling rate. */
static LONG advance_duck(LONG current, int talking, DWORD elapsed)
{
    LONG target = talking ? g_duck_target : 0;
    LONG step = (LONG)((-g_duck_target * (elapsed > 1000 ? 1000 : elapsed) +
                       (talking ? 99 : 499)) / (talking ? 100 : 500));
    if (current > target) return current - step < target ? target : current - step;
    if (current < target) return current + step > target ? target : current + step;
    return current;
}

static void warm_audio(void)
{
    DWORD start = GetTickCount();
    WAVEFORMATEX format = {WAVE_FORMAT_PCM, 1, 20000, 40000, 2, 16, 0};
    HWAVEOUT device;
    WAVEHDR header;
    int16_t silence[200] = {0};
    audio_lock();
    if(!imported_count) open_archive();
    audio_unlock();
    /* A separate, short zero-filled buffer cannot take ownership of dialogue. */
    if (waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        ZeroMemory(&header, sizeof header);
        header.lpData = (LPSTR)silence; header.dwBufferLength = sizeof silence;
        if (waveOutPrepareHeader(device, &header, sizeof header) == MMSYSERR_NOERROR) {
            if (waveOutWrite(device, &header, sizeof header) == MMSYSERR_NOERROR) {
                DWORD wait_start = GetTickCount();
                while (!(header.dwFlags & WHDR_DONE) && GetTickCount() - wait_start < 500) Sleep(5);
            }
            waveOutReset(device);
            waveOutUnprepareHeader(device, &header, sizeof header);
        }
        waveOutClose(device);
    }
    plog("# silent audio warmup finished in %lu ms; voice entries %lu\r\n", GetTickCount() - start, imported_count?(DWORD)imported_count:g_archive_count);
}

typedef struct { int active,waiting; DWORD ended; } DuckRelease;
/* Hold attenuation after speech ends, bridging short gaps between lines.
 * A new voice cancels the pending release; disabling ducking bypasses it. */
static int duck_should_hold(DuckRelease *s,DWORD now,int enabled,int talking,int autoplay)
{
    if(!enabled) { s->active=s->waiting=0;return 0; }
    /* Manual reading retains the original immediate 500ms recovery. Turning
     * Auto off also cancels an already pending post-voice hold. */
    if(!autoplay) { s->active=talking;s->waiting=0;return talking; }
    if(talking) { s->active=1;s->waiting=0;return 1; }
    if(s->active) { s->active=0;s->waiting=1;s->ended=now; }
    if(s->waiting && now-s->ended<g_duck_release_ms) return 1;
    s->waiting=0;return 0;
}

static DWORD WINAPI audio_monitor(void *unused)
{
    /* Runs outside DllMain's loader lock. Audio ownership/focus changes use the
     * same lock as dialogue playback; the BGM hook reads an atomic attenuation. */
    DWORD previous = GetTickCount();
    DuckRelease release={0};
    (void)unused;
    warm_audio();
    previous = GetTickCount();
    for (;;) {
        DWORD now, pid=0, idle_timeout;
        int talking, active, reading;
        audio_lock();
        now=GetTickCount();
        idle_timeout=expire_spare(now);
        tabula_poll();
        reading=tabula.next!=0;
        active=voice_is_active();
        if(active) {
            GetWindowThreadProcessId(GetForegroundWindow(), &pid);
            update_focus(pid == GetCurrentProcessId());
        }
        talking = duck_should_hold(&release,now,g_duck_enabled && g_volume>0,
                                   active,read_auto_enabled());
        audio_unlock();
        InterlockedExchange(&g_duck_db, advance_duck(g_duck_db, talking, now - previous));
        previous = now;
        /* An auto-reset event retains a wake even if a line starts between
         * unlocking and waiting. Never sleep through a pause or a BGM ramp. */
        if(audio_wake && !active && !talking && !g_duck_db && !reading) {
            if(WaitForSingleObject(audio_wake,idle_timeout)==WAIT_FAILED) Sleep(20);
            previous=GetTickCount();
        } else Sleep(20);
    }
    return 0;
}

static INIT_ONCE g_monitor_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK start_audio_monitor(PINIT_ONCE once, PVOID param, PVOID *context)
{
    HANDLE thread;
    HMODULE pinned;
    (void)once; (void)param; (void)context;
    if (!g_hooks_installed) return TRUE;
    /* The game hooks and monitor live until process exit. Never unload their code. */
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCSTR)&audio_monitor, &pinned)) return FALSE;
    /* Process-lifetime event, like the pinned monitor. Fall back to polling
     * on systems where event creation fails. */
    audio_lock();
    if(!audio_wake) audio_wake=CreateEventA(NULL,FALSE,FALSE,NULL);
    audio_unlock();
    thread = CreateThread(NULL, 0, audio_monitor, NULL, 0, NULL);
    if (!thread) { plog("# audio monitor failed: %lu\r\n", GetLastError()); return FALSE; }
    CloseHandle(thread);
    return TRUE;
}

static LONG bgm_volume(int master, int fade, LONG duck)
{
    LONG volume;
    if (master < 0) master = 0;
    if (master > 1024) master = 1024;
    if (fade < 0) fade = 0;
    if (fade > 1024) fade = 1024;
    volume = (((master * fade) >> 10) * 6000) / 1024 - 6000 + duck;
    return volume < -10000 ? -10000 : volume > 0 ? 0 : volume;
}

typedef HRESULT (WINAPI *BufferSetVolume)(void *, LONG);
static void apply_bgm_streams(uint8_t **streams, int master, LONG duck)
{
    static LONG previous_duck;
    int i;
    if (!duck && !previous_duck) return;
    /* Called on the game's audio thread, after both music streams update.
     * Stream+0x40 is its DirectSound buffer; +0x44 is its current fade level.
     * Do not alter the master setting or the fade's target/timing fields. */
    for (i = 0; i < 2; ++i) {
        uint8_t *stream = streams[i];
        void *buffer;
        void **vtable;
        if (!stream || !*(uint32_t *)(stream + 0x0c)) continue;
        buffer = *(void **)(stream + 0x40);
        if (!buffer) continue;
        vtable = *(void ***)buffer;
        ((BufferSetVolume)vtable[15])(buffer,
            bgm_volume(master, *(int *)(stream + 0x44), duck));
    }
    previous_duck = duck;
}

static void apply_bgm_duck(void)
{
    apply_bgm_streams((uint8_t **)0x5dd590, *(int *)0x569dcc,
                     InterlockedCompareExchange(&g_duck_db, 0, 0));
}

typedef void (__attribute__((thiscall)) *AudioThreadCheck)(void *);
static void __attribute__((fastcall)) on_audio_tick(void *self, void *unused)
{
    (void)unused;
    apply_bgm_duck();
    ((AudioThreadCheck)0x4edcc0)(self);
}

static int install_bgm_hook(void)
{
    uint8_t *site = (uint8_t *)0x4d5b3a;
    static const uint8_t expected[] = {0xe8, 0x81, 0x81, 0x01, 0x00};
    /* Check the volume formula and stream loop too, not just the call target. */
    static const uint8_t volume_code[] = {0xa1,0xcc,0x9d,0x56,0x00,0x0f,0xaf,0xc2};
    static const uint8_t stream_code[] = {0x8b,0x8e,0x90,0xd5,0x5d,0x00};
    DWORD old, ignored;
    if (IsBadReadPtr(site, 5) || memcmp(site, expected, 5) ||
        IsBadReadPtr((void *)0x4d582f, sizeof volume_code) ||
        memcmp((void *)0x4d582f, volume_code, sizeof volume_code) ||
        memcmp((void *)0x4d5b20, stream_code, sizeof stream_code)) {
        plog("# BGM ducking unavailable: unexpected or modified audio code\r\n");
        return 0;
    }
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *(int32_t *)(site + 1) = (int32_t)((uint32_t)&on_audio_tick - (0x4d5b3a + 5));
    VirtualProtect(site, 5, old, &ignored);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    plog("# BGM ducking installed: %d percent, 100ms attack / 500ms recovery\r\n", g_bgm_percent);
    return 1;
}
