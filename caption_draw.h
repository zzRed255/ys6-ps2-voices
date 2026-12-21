/* Substitute only the texture passed to SetTexture. The original picture
 * still owns its resource, dimensions, animation and fade. The portrait
 * mod can independently choose a texture at the preceding instruction. */
typedef struct { int id; void *texture; } CaptionSlot;
/* Preserve the checkbox even if the dialogue loader falls back to PC
 * text. The DDS files are independent of konami.bin and voice language. */
static int konami_pictures;
static CaptionSlot caption_cache[3];
static void *caption_device;
static unsigned caption_cursor;
static DWORD caption_failed;

static int caption_id(const char *name)
{
    if((name[0]!='v' && name[0]!='V') || name[1]!='1' ||
       name[2]<'0' || name[2]>'9' || name[3]<'0' || name[3]>'9' ||
       (name[4] && _strnicmp(name+4,".dds",5))) return -1;
    unsigned number=100+10*(name[2]-'0')+name[3]-'0',index=0;
    for(unsigned i=0;i<sizeof caption_groups/sizeof *caption_groups;i++) {
        const CaptionGroup *g=caption_groups+i;
        if(number-g->first<g->count) return index+(number-g->first);
        index+=g->count;
    }
    return -1;
}

static void *caption_select(void *device,void *original,const char *name)
{
    if(!konami_pictures || !device || !original) return original;
    int id=caption_id(name);
    if(id<0) return original;
    if(device!=caption_device) {
        for(int i=0;i<3;i++) menu_release_texture(&caption_cache[i].texture);
        caption_device=device;
        caption_failed=caption_cursor=0;
    }
    if(caption_failed&(1u<<id)) return original;
    for(int i=0;i<3;i++)
        if(caption_cache[i].texture && caption_cache[i].id==id)
            return caption_cache[i].texture;
    char file[]="v000.dds";
    memcpy(file+1,name+1,3);
    menu_resolve_loader();
    void *tex=menu_load_texture?menu_load_asset(device,file):NULL;
    if(!tex) {
        caption_failed|=1u<<id; /* Don't retry a missing DDS every frame. */
        plog("CAPTION %s using PC image. Reimport from US ISO or use Verify / Repair.\r\n",file);
        return original;
    }
    CaptionSlot *slot=&caption_cache[caption_cursor++%3];
    menu_release_texture(&slot->texture);
    slot->texture=tex;
    slot->id=id;
    plog("CAPTION %s English PS2 image\r\n",file);
    return tex;
}

static void *__attribute__((used,noinline,force_align_arg_pointer)) __cdecl
caption_bind(BYTE *picture,void *original)
{
    return caption_select(*(void **)0x5da320,original,(char *)picture+0x168);
}

/* ESI holds the native picture and EAX holds the proposed texture.
 * Replay the displaced CMP last so the following JE sees its flags. */
static void __attribute__((naked,noinline)) caption_stub(void)
{
    __asm__ volatile("pushl %ecx; pushl %edx; pushl %eax; pushl %esi;"
        "call _caption_bind; addl $8,%esp; popl %edx; popl %ecx;"
        "cmpl %eax,0x5d95c4; ret");
}

static int caption_patch(BYTE *site)
{
    static const BYTE expected[]={0x39,0x05,0xc4,0x95,0x5d,0x00,0x74,0x19,
                                  0x8b,0x0d,0x20,0xa3,0x5d,0x00};
    DWORD old,tmp;
    if(IsBadReadPtr(site,sizeof expected) || memcmp(site,expected,sizeof expected) ||
       !VirtualProtect(site,6,PAGE_EXECUTE_READWRITE,&old)) return 0;
    site[0]=0xe8;
    *(DWORD *)(site+1)=(DWORD)caption_stub-(DWORD)(site+5);
    site[5]=0x90;
    VirtualProtect(site,6,old,&tmp);
    FlushInstructionCache(GetCurrentProcess(),site,6);
    return 1;
}
