/* Unvoiced hesitation pages: UTF-8 (EN), CP932 (JP), or ASCII dots.
 * Ordinary dialogue containing an ellipsis retains its normal text sounds. */
static int ellipsis_only(const char *text)
{
    const unsigned char *p=(const unsigned char *)text;
    unsigned dots=0, scanned=0;
    if(!p) return 0;
    while(scanned++<8192 && !IsBadReadPtr(p,1) && *p) {
        if(*p=='.') { dots++; p++; }
        else if(*p==' ' || *p=='\t' || *p=='\r' || *p=='\n') p++;
        else if(!IsBadReadPtr(p,2) && p[0]=='\\' && p[1]=='n') p+=2;
        else if(!IsBadReadPtr(p,2) && p[0]==0x81 && p[1]==0x63) { dots+=3; p+=2; }
        else if(!IsBadReadPtr(p,3) && p[0]==0xe2 && p[1]==0x80 && p[2]==0xa6) { dots+=3; p+=3; }
        else if(!IsBadReadPtr(p,2) && p[0]==0x81 && p[1]==0x40) p+=2;
        else return 0;
    }
    return scanned<=8192 && !IsBadReadPtr(p,1) && !*p && dots>=3;
}

static int napi_clip_name(const char *name)
{
    return name && (!_strnicmp(name,"V_Napis_",8) || !_strnicmp(name,"V_Napi_",7));
}

/* effectdef.txt identifies 295 as event/e_napi_voice. Scripts issue PlaySound
 * immediately BEFORE ShowPicture. Defer only that adjacent pair until actual
 * playback is known. Missing/reassigned clips retain the effect in this tick. */
#define NAPI_SOUND_ID 295
static uint32_t g_napi_pending_owner, g_napi_pending_pc;
static int g_napi_pending_volume;

static void finish_napi_sound(uint32_t owner,uint32_t pc,int caption_id)
{
    if(!g_napi_pending_owner) return;
    if(owner!=g_napi_pending_owner || pc!=g_napi_pending_pc ||
       !caption_id || g_texture_voice!=caption_id || !g_napi_voice || !voice_is_active())
        g_orig_sound(NAPI_SOUND_ID,g_napi_pending_volume);
    g_napi_pending_owner=0;
}

void script_sound(uint32_t *r) __asm__("_script_sound");
void __attribute__((noinline,used)) script_sound(uint32_t *r)
{
    const uint32_t *args=(const uint32_t *)r[1]; /* ESI: opcode operands */
    uint32_t owner=r[4];                       /* EBX: GoScript */
    if(IsBadReadPtr(args,8)) return;
    audio_lock();
    if(g_napi_pending_owner) finish_napi_sound(0,0,0);
    if(args[0]==NAPI_SOUND_ID && !IsBadReadPtr(args,24) &&
       args[2]==0x0205a003 && !IsBadReadPtr((void *)owner,0x1b8)) {
        g_napi_pending_owner=owner;
        /* PC points past PlaySound; ShowPicture consumes four more words. */
        g_napi_pending_pc=*(uint32_t *)(owner+0x1b4)+4;
        g_napi_pending_volume=(int)args[1];
    } else if(args[0]!=NAPI_SOUND_ID || !g_napi_voice || !voice_is_active()) {
        g_orig_sound((int)args[0],(int)args[1]);
    }
    audio_unlock();
}

void script_sound_stub(void) __asm__("_script_sound_stub");
/* CALL replacement: retain the cdecl stack, registers and flags. */
__asm__(".text\n.globl _script_sound_stub\n_script_sound_stub:\n"
        "pushfl\n pushal\n movl %esp,%eax\n pushl %eax\n"
        "call _script_sound\n addl $4,%esp\n popal\n popfl\n ret\n");
