/* S_4000/SelTaburasu1..5 show v110..114, wait 60 ticks, then wait
 * for input. US PS2 scripts insert opcode 0x1290 sequences at that point.
 * Do not block the PC input wait or trigger playback on texture preload.
 * All access to tabula is under audio_lock. */
static const struct {
    const char *image, *script;
    unsigned first, jp, en;
} readings[]={
    {"v110","SelTaburasu1",600,4,3}, /* Blue */
    {"v111","SelTaburasu2",620,4,4}, /* Red */
    {"v112","SelTaburasu3",640,5,3}, /* Gold */
    {"v113","SelTaburasu4",660,5,4}, /* Black */
    {"v114","SelTaburasu5",680,5,3}  /* White. English 683 duplicates 663. */
};

static int tabula_number(const char *image)
{
    if(!image || IsBadStringPtrA(image,9)) return 0;
    unsigned len=0;
    while(len<9 && image[len]) len++;
    if(len!=4 && len!=8) return 0;
    for(int i=0;i<5;i++)
        if(!_strnicmp(image,readings[i].image,4) &&
           (!image[4] || !_stricmp(image+4,".dds"))) return i+1;
    return 0;
}

static void tabula_show(uint32_t owner,int number,const char *script,uint32_t next)
{
    /* ShowPicture ends at file offset 0x40, word 7 relative to 0x24. */
    if(!owner || !number || next!=7 || lstrcmpiA(script,readings[number-1].script)) return;
    if(tabula.owner) stop_voice();
    tabula=(TabulaReading){owner,number,0,0};
    plog("TABULA %s armed\r\n",script);
}

static void tabula_hide(uint32_t owner,int number)
{
    if(number && tabula.owner==owner && tabula.number==number) {
        plog("TABULA %s hidden\r\n",readings[number-1].image);
        stop_voice();
    }
}

static void tabula_next(void)
{
    /* Normal clip replacement clears ownership. Restore it only after
     * successfully queuing a part, never after manual cancellation. */
    TabulaReading r=tabula;
    while(r.next<r.end) {
        char wav[32];
        wsprintfA(wav,"V_Augus_%03d.wav",r.next++);
        if(play_clip_locked(wav)) {
            tabula=r;
            g_voiced_dialogue=0;
            plog("TABULA %s playing %s\r\n",readings[r.number-1].image,wav);
            return;
        }
        plog("TABULA missing %s\r\n",wav);
    }
    plog("TABULA %s complete\r\n",readings[r.number-1].image);
    stop_voice();
}

static void tabula_fetch(uint32_t owner,uint32_t pc)
{
    /* Word 9 (0x48) is the native button wait. It can repeat. */
    if(!tabula.owner || owner!=tabula.owner || tabula.next || pc!=9) return;
    int i=tabula.number-1;
    int en=imported_count?imported_english:
           (open_archive()?g_archive_english:preferred_english);
    tabula.next=readings[i].first;
    tabula.end=tabula.next+(en?readings[i].en:readings[i].jp);
    tabula_next();
}

static void tabula_poll(void)
{
    if(tabula.next && !g_paused && g_wave &&
       (*(volatile DWORD *)&g_wave_header.dwFlags & WHDR_DONE)) tabula_next();
}
