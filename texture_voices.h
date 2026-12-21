/* Script image captions use ShowPicture (0x5a0) / HidePicture (0x5b0), not Say.
 * Hook only their interpreter call sites: resource preloading and frame drawing
 * must never trigger speech. Names are shared by JP and English data archives.
 * Included after playback; all voice state is guarded by the audio lock. */
static void texture_shown(const char *name)
{
    int id = texture_voice_id(name);
    if (!id) return; /* Backgrounds and unrelated images do not interrupt speech. */
    audio_lock();
    if (g_texture_voice != id) {
        const TextureVoice *entry = &g_texture_voices[id-1];
        int played = play_clip(entry->wav);
        if (played) {
            g_texture_voice = id;
            /* Image captions have no dialogue page to dismiss or text boops.
             * Their matching hide command owns the stop; regular waits don't. */
            g_voice_owner = 0;
            g_voiced_dialogue = 0;
        }
        plog("TEXTURE show=%s.dds clip=%s %s\r\n", entry->texture, entry->wav,
             played ? "playing" : "FAILED");
    }
    audio_unlock();
}

static void texture_hidden(const char *name)
{
    int id = texture_voice_id(name);
    audio_lock();
    if (id && g_texture_voice == id) {
        plog("TEXTURE hide=%s.dds STOP\r\n", g_texture_voices[id-1].texture);
        stop_voice();
    }
    audio_unlock();
}

typedef void (__attribute__((thiscall)) *ShowPicture)(void *, const char *, const float *);
typedef void (__attribute__((thiscall)) *HidePicture)(void *, const char *);
static ShowPicture g_orig_picture_show = (ShowPicture)0x4979e0;
static HidePicture g_orig_picture_hide = (HidePicture)0x4978c0;

/* fastcall's unused EDX bridges thiscall's ECX receiver. Both conventions pop
 * the same stack arguments (show: 8 bytes, hide: 4). Call the original first. */
static void __attribute__((fastcall)) on_picture_show(void *self, void *unused,
                                                     const char *name, const float *xy)
{
    (void)unused;
    g_orig_picture_show(self, name, xy);
    texture_shown(name);
    int number=tabula_number(name);
    if(number) ensure_voice_start();
    audio_lock();
    finish_napi_sound((uint32_t)self,IsBadReadPtr(self,0x1b8)?0:
                      *(uint32_t *)((uint8_t *)self+0x1b4),texture_voice_id(name));
    audio_unlock();
    /* Show has three operands, so the interpreter's next-word PC is four
     * words beyond its opcode. Arm only the exact audited script occurrence. */
    if (!IsBadReadPtr(self,0x1b8)) {
        char script[40];
        uint32_t next=*(uint32_t *)((uint8_t *)self+0x1b4);
        int id=texture_voice_id(name);
        CopyMemory(script,(uint8_t *)self+0x164,39); script[39]=0;
        audio_lock();
        if(g_auto_enabled && number)
            tabula_show((uint32_t)self,number,script,next);
        if (id && g_texture_voice==id && next>=4 && next<0x100000)
            auto_arm((uint32_t)self,1,(uint32_t)id,0x24+(next-4)*4,current_scene_hash(),script);
        audio_unlock();
    }
}

static void __attribute__((fastcall)) on_picture_hide(void *self, void *unused, const char *name)
{
    (void)unused;
    g_orig_picture_hide(self, name);
    texture_hidden(name);
    audio_lock();
    tabula_hide((uint32_t)self,tabula_number(name));
    audio_unlock();
}

static int install_texture_hooks(void)
{
    uint8_t *show = (uint8_t *)0x491d17, *hide = (uint8_t *)0x491d37;
    uint8_t *sound = (uint8_t *)0x49194a;
    DWORD old, ignored;
    SIZE_T span = (SIZE_T)(hide + 5 - sound);
    /* All three sites share a page. Validate them before changing any; an
     * incompatible executable retains normal pictures and existing Say audio. */
    if (IsBadReadPtr(show, 5) || IsBadReadPtr(hide, 5) || IsBadReadPtr(sound,5) ||
        sound[0]!=0xe8 || (uint32_t)(sound+5)+*(int32_t *)(sound+1)!=SOUND_FUNC ||
        show[0] != 0xe8 || hide[0] != 0xe8 ||
        (uint32_t)(show+5) + *(int32_t *)(show+1) != 0x4979e0 ||
        (uint32_t)(hide+5) + *(int32_t *)(hide+1) != 0x4978c0 ||
        !VirtualProtect(sound, span, PAGE_EXECUTE_READWRITE, &old)) {
        plog("# texture voice hooks NOT installed (unexpected code or protection)\r\n");
        return 0;
    }
    *(int32_t *)(show+1) = (int32_t)((uint32_t)&on_picture_show - (uint32_t)(show+5));
    *(int32_t *)(hide+1) = (int32_t)((uint32_t)&on_picture_hide - (uint32_t)(hide+5));
    *(int32_t *)(sound+1) = (int32_t)((uint32_t)&script_sound_stub - (uint32_t)(sound+5));
    VirtualProtect(sound, span, old, &ignored);
    FlushInstructionCache(GetCurrentProcess(), sound, span);
    plog("# texture voice hooks INSTALLED (18 captions, 5 tabulae)\r\n");
    return 1;
}
