/* Optional reading mode, separate from the mandatory voice-completion waits
 * for scripted cutscenes. The type-0x16 text window owns scrolling/confirmation;
 * choice windows (type 0x15) and bare script waits never enter this path. */
typedef struct {
    int enabled, special_held, timing, unvoiced;
    DWORD ready_since, last_tick;
} ReadAutoState;
static ReadAutoState read_auto_state;
static int read_auto_enabled(void) { return read_auto_state.enabled; }
/* Load once at launch; persist only an actual toggle, never every frame.
 * Saving immediately also preserves the preference after an abnormal exit. */
static void read_auto_load(const char *ini)
{
    char value[32];
    GetPrivateProfileStringA("voice","autoplay","false",value,sizeof value,ini);
    read_auto_state.enabled=!lstrcmpiA(value,"true") || !lstrcmpiA(value,"1");
}
static void read_auto_save(int before,int after)
{
    char ini[MAX_PATH];
    if(before==after) return;
    lstrcpyA(ini,g_dir);lstrcatA(ini,"ys6voice.ini");
    if(!WritePrivateProfileStringA("voice","autoplay",after?"true":"false",ini))
        plog("# Could not save autoplay (error %lu)\r\n",GetLastError());
}
static uint32_t read_auto_owner, read_auto_scene;
static int read_auto_installed;
static MenuVoid read_auto_native_update=(MenuVoid)0x49e700;
typedef void (__cdecl *ReadAutoDraw)(void *,void *);
static ReadAutoDraw read_auto_native_draw=(ReadAutoDraw)0x49e040;
static void *read_auto_device,*read_auto_texture;
static int read_auto_asset_tried,read_auto_sprite_ready;
static uint32_t read_auto_sprite[0xac/4];
static BOOL (WINAPI *read_auto_play_sound)(LPCSTR,HMODULE,DWORD)=PlaySoundA;

static uint8_t *read_auto_sound_buffer;
static int read_auto_sfx_volume(void) { return *(int *)0x569e10; }
static int (*read_auto_get_sfx_volume)(void)=read_auto_sfx_volume;

/* Match the native SFX DirectSound curve (4d4a40), without changing the
 * system/device volume or the dialogue channel. Zero is explicitly silent. */
static double read_auto_sfx_gain(int volume)
{
    if(volume<=0) return 0;
    if(volume>=1024) return 1;
    return pow(10.0,((volume*6000)/1024-6000)/2000.0);
}

/* PlaySound's asynchronous memory buffer must stay alive until playback ends.
 * Stop our previous effect before freeing/replacing it; reload the custom WAV
 * on each toggle so volume changes never accumulate in already-scaled samples. */
static void read_auto_feedback(int before,int after)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD size,high,pcm_size,i;
    uint8_t *buf,*pcm;
    WAVEFORMATEX fmt;
    double gain;
    if(before==after) return;
    if(read_auto_sound_buffer) {
        read_auto_play_sound(NULL,NULL,0);
        HeapFree(GetProcessHeap(),0,read_auto_sound_buffer);
        read_auto_sound_buffer=NULL;
    }
    gain=read_auto_sfx_gain(read_auto_get_sfx_volume());
    if(!gain) return;
    if(!menu_asset_path(path,after?"auto_sound.wav":"auto_sound_off.wav")) goto native;
    file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE) goto native;
    size=GetFileSize(file,&high);
    if(high || size<12 || size>MAX_AUDIO_BYTES) { CloseHandle(file);goto native; }
    buf=HeapAlloc(GetProcessHeap(),0,size);
    if(!buf || !read_at(file,0,buf,size)) {
        CloseHandle(file);if(buf) HeapFree(GetProcessHeap(),0,buf);goto native;
    }
    CloseHandle(file);
    if(!pcm_chunks(buf,size,&fmt,&pcm,&pcm_size)) {
        HeapFree(GetProcessHeap(),0,buf);goto native;
    }
    for(i=0;i<pcm_size/2;i++)
        ((int16_t *)pcm)[i]=(int16_t)(((int16_t *)pcm)[i]*gain);
    read_auto_sound_buffer=buf;
    if(read_auto_play_sound((LPCSTR)buf,NULL,SND_MEMORY|SND_ASYNC|SND_NODEFAULT)) return;
    HeapFree(GetProcessHeap(),0,buf);
    read_auto_sound_buffer=NULL;
native:
    /* Ys VI effectdef.txt assigns 3 to sys/s_move and 1 to sys/s_cancel.
     * Match native menu calls: full per-effect level, global SFX gain applied
     * by the game. This runs on the dialogue thread after audio_unlock(). */
    g_orig_sound(after?3:1,1024);
}

/* The configured delay of uninterrupted foreground readiness is required. This also
 * prevents alt-tab/pause time or a stalled frame from expiring the timer. */
static int read_auto_step(ReadAutoState *s,DWORD now,int allowed,int ready,
                          int speaking,int special_down,int special_held)
{
    if(allowed && special_down && !s->special_held) {
        s->enabled=!s->enabled;
        s->timing=0;
    }
    s->special_held=special_held;
    if(!allowed || !s->enabled || !ready || speaking) {
        s->timing=0;s->last_tick=now;return 0;
    }
    if(!s->timing || now-s->last_tick>250) {
        s->ready_since=now;s->timing=1;
    }
    s->last_tick=now;
    if(now-s->ready_since<g_autoplay_ms*(s->unvoiced?4u:1u)) return 0;
    s->timing=0;
    return 1;
}

static void read_auto_begin(uint32_t owner,uint32_t scene)
{
    read_auto_owner=owner;read_auto_scene=scene;read_auto_state.timing=0;
    read_auto_state.unvoiced=1;
}
/* Ellipsis-only pauses use the short delay even without a playable voice.
 * Reuse the text-sound classifier, including its Japanese/control-code rules. */
static void read_auto_classify_page(int voiced,const char *text)
{
    read_auto_state.unvoiced=!voiced && !ellipsis_only(text);
}
/* 578c01 selects native logic ticks, not pause state. Render-only updates
 * alternate with logic updates during normal play: do not reset the timer or
 * consume stale action edges on those frames. Real focus/pause/hidden states
 * still reset immediately; a long gap is handled by read_auto_step. */
static int read_auto_tick(ReadAutoState *s,DWORD now,int allowed,int logic_tick,
                          int ready,int speaking,int pressed,int held)
{
    if(allowed && !logic_tick) return 0;
    return read_auto_step(s,now,allowed,ready,speaking,pressed,held);
}
static void read_auto_finish(uint32_t owner)
{
    if(read_auto_owner==owner) { read_auto_owner=0;read_auto_state.timing=0; }
}
static int read_auto_owns(uint8_t *window)
{
    if(!read_auto_owner || IsBadReadPtr((void *)read_auto_owner,0x20c) ||
       IsBadReadPtr(window,0x2b6)) return 0;
    if(read_auto_scene && current_scene_hash()!=read_auto_scene) {
        read_auto_finish(read_auto_owner);return 0;
    }
    return *(uint32_t *)window==0x533b64 &&
           *(void **)(read_auto_owner+0x208)==window;
}

static void __attribute__((fastcall)) read_auto_update(void *object,void *unused)
{
    uint8_t *w=object;
    uint32_t slot,held=0,pressed=0;DWORD pid=0;
    int allowed,ready,speaking,before,after;
    (void)unused;
    read_auto_native_update(object);
    if(!read_auto_owns(w)) return;
    slot=*(uint32_t *)0x5db224;
    if(slot<2) {
        /* Native action bit 2 is Use Special, combined across the configured
         * keyboard/controller/mouse bindings by 4d4560..4d4690. */
        uint32_t *input=(uint32_t *)(0x5db228+slot*0x34);
        held=input[8];pressed=input[9];
    }
    /* Disabled Auto only tracks the Use Special edge. Avoid foreground IPC,
     * timer and audio calls on every ordinary dialogue frame. */
    if(!read_auto_state.enabled && !(pressed&4)) {
        if(*(uint8_t *)0x578c01) read_auto_state.special_held=!!(held&4);
        return;
    }
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    allowed=slot<2 && pid==GetCurrentProcessId() &&
            !*(uint8_t *)0x577d07 &&
            !w[0x2b5] && !w[0x2b1];
    /* 2ac = scrolling complete, 2ad = script requested button confirmation.
     * Never shorten an explicitly timed or non-interactive text display. */
    ready=w[0x2ac] && w[0x2ad] && *(float *)(w+0x284)>=1.0f;
    audio_lock();
    before=read_auto_state.enabled;
    speaking=g_voice_owner==read_auto_owner && voice_is_active();
    if(read_auto_tick(&read_auto_state,GetTickCount(),allowed,
                      *(uint8_t *)0x578c01,ready,speaking,
                      !!(pressed&4),!!(held&4)))
        w[0x2b1]=1; /* Same dismissal flag as the native OK path. */
    after=read_auto_state.enabled;
    audio_unlock();
    read_auto_save(before,after);
    read_auto_feedback(before,after);
}

/* Native dot specular highlight at 49de3e..49de7f. Its triangle wave is
 * derived from the same confirmation counter, keeping both pulses in phase.
 * Specular adds brightness instead of tinting/darkening the custom DDS. */
static uint32_t read_auto_marker_highlight(uint32_t ticks)
{
    uint32_t pulse=((ticks*12u)>>1)&511u;
    if(pulse>=256) pulse=512-pulse;
    return 0xff000000u|((pulse/3)<<16)|((pulse/3)<<8)|(pulse>>4);
}

/* Mirror the green dot's visibility at 49e27f and fade at 49de15:
 * its native counter advances only after scrolling and confirmation are ready.
 * The first 21 ticks use counter*12 alpha; later ticks use window opacity. */
static unsigned read_auto_marker_alpha(const uint8_t *w,int dot_blocked)
{
    uint32_t ticks=*(const uint32_t *)(w+0x2a4);
    float alpha=*(const float *)(w+0x284);
    if(!ticks || dot_blocked || w[0x2b1] || w[0x2b5]) return 0;
    if(ticks<22) return ticks*12;
    if(alpha<0) alpha=0;
    if(alpha>1) alpha=1;
    return (unsigned)(alpha*255);
}

static void __cdecl read_auto_draw(void *context,void *object)
{
    uint8_t *w=object;
    void *device;
    unsigned alpha;
    read_auto_native_draw(context,object);
    if(!read_auto_state.enabled || !read_auto_owns(w) || w[0x2b1] || w[0x2b5]) return;
    alpha=read_auto_marker_alpha(w,*(int *)0x559fcc);
    if(!alpha) return;
    device=*(void **)0x5da320;
    if(!device) return;
    if(device!=read_auto_device) {
        menu_release_texture(&read_auto_texture);
        read_auto_device=device;read_auto_asset_tried=0;
    }
    if(!read_auto_asset_tried) {
        menu_prepare_assets(device); /* Resolves the existing game's D3DX loader. */
        read_auto_asset_tried=1;
        if(menu_load_texture) read_auto_texture=menu_load_asset(device,"auto_sign.dds");
    }
    if(!read_auto_texture) return;
    if(!read_auto_sprite_ready) {
        menu_ui_init(read_auto_sprite);read_auto_sprite_ready=1;
    }
    /* The green indicator is a procedural 6x6 quad at (569.5,439.5),
     * supplied to 49dde0 by 49e2b0. Keep the user's finalized +8,+13 offsets.
     * Native UI scaling handles screen resolution and widescreen adjustment. */
    menu_rect(read_auto_sprite,*(float *)0x533c04+3-20+8,
              *(float *)0x533c08-15+13,40,12,2,0);
    menu_uv(read_auto_sprite,0,0,1,1);
    *(void **)((uint8_t *)read_auto_sprite+0x60)=read_auto_texture;
    *(uint32_t *)((uint8_t *)read_auto_sprite+0x28)=(alpha<<24)|0xffffff;
    *(uint32_t *)((uint8_t *)read_auto_sprite+0x2c)=
        read_auto_marker_highlight(*(uint32_t *)(w+0x2a4));
    /* Native dialogue mode: texture alpha * vertex alpha, SRCALPHA /
     * INVSRCALPHA blending. Constructor default 1 disables blending; bit 0x40
     * enables it through 4e1880, keeping the game's render-state cache coherent. */
    *(uint32_t *)((uint8_t *)read_auto_sprite+0x64)=0x20041;
    menu_ui_draw(read_auto_sprite);
}

static int install_read_auto(void)
{
    uint32_t *update=(uint32_t *)0x533b6c;
    uint8_t *draw=(uint8_t *)0x49ea2b;
    static const uint8_t expected[]={0xc7,0x40,0x0c,0x40,0xe0,0x49,0x00};
    DWORD old_update,old_draw,ignored;
    if(IsBadReadPtr(update,4) || *update!=0x49e700 ||
       IsBadReadPtr(draw,sizeof expected) || memcmp(draw,expected,sizeof expected)) return 0;
    if(!VirtualProtect(update,4,PAGE_READWRITE,&old_update)) return 0;
    if(!VirtualProtect(draw,sizeof expected,PAGE_EXECUTE_READWRITE,&old_draw)) {
        VirtualProtect(update,4,old_update,&ignored);return 0;
    }
    *update=(uint32_t)&read_auto_update;
    *(uint32_t *)(draw+3)=(uint32_t)&read_auto_draw;
    VirtualProtect(update,4,old_update,&ignored);
    VirtualProtect(draw,sizeof expected,old_draw,&ignored);
    FlushInstructionCache(GetCurrentProcess(),draw,sizeof expected);
    return 1;
}
