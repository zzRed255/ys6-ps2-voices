/* Pass a script output folder and a folder containing Data.ysd and the map. Include trailing separators. */
#include <assert.h>
#include <stdio.h>
#include "../main.c"

int main(int argc,char **argv)
{
    int i,id,count=0,matched=0,used=0;
    BYTE seen[4175]={0};
    const char *fallback="original";
    char bad[160]={0};
    assert(argc==3);
    lstrcpyA(g_dir,argv[2]);
    load_map();
    assert(g_nmap);
    HANDLE archive=konami_open();
    assert(archive!=INVALID_HANDLE_VALUE);
    static char expected[KONAMI_SLOTS][160];
    for(unsigned k=0;k<sizeof konami_blocks/sizeof *konami_blocks;k++)
        assert(konami_extract_at(archive,0,k,NULL,NULL));
    CloseHandle(archive);
    memcpy(expected,konami_text,sizeof expected);
    memset(konami_text,0,sizeof konami_text);
    lstrcpyA(g_dir,argv[1]);
    assert(script_load());
    assert(strstr(konami_text[2392],"\\nnamed <color:0xffBBFDC2>Ur<color:> when "));
    int verified=0,green=0,blue=0,resets=0;
    for(i=1;i<KONAMI_SLOTS;i++) if(konami_pages[i].length) {
        assert(*expected[i] && !strcmp(expected[i],konami_text[i]));
        verified++;
    }
    printf("PASS %d script entries equal archive, %lu bytes\n",verified,script_layout(NULL));
    assert(konami_dialogue("ps2_04081.wav",1,fallback,0,0)==fallback);
    konami_enabled=1;
    assert(konami_dialogue("ps2_04081.wav",0,fallback,0,0)==fallback);
    assert(konami_dialogue(NULL,1,fallback,0,0)==fallback);
    assert(konami_dialogue("custom.wav",1,fallback,0,0)==fallback);
    lstrcpyA(g_dir,argv[1]);
    assert(voice_lookup("ps2_04081.wav",1,1)==4037);
    assert(konami_dialogue("ps2_04081.wav",1,fallback,0,0)!=fallback);
    konami_copy(bad,(const BYTE *)"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",&konami_pages[4038]);
    assert(!bad[0]);
    for(i=1;i<=4172;i++) {
        char wav[32];
        const char *page;
        sprintf(wav,"en_ps2_%05d.wav",i);
        page=konami_dialogue(wav,1,fallback,0,0);
        if(!konami_pages[i].length) { assert(page==fallback); continue; }
        assert(page!=fallback && *page && !strstr(page,"<scale:"));
        count++;
    }
    assert(count==KONAMI_COUNT);
    for(i=0;i<KONAMI_SLOTS-4175;i++) {
        const KonamiRoute *r=&konami_routes[i];
        char wav[32];
        sprintf(wav,"en_ps2_%05d.wav",r->voice);
        assert(konami_dialogue(wav,1,fallback,r->hash,r->offset)==konami_text[r->slot]);
        assert(konami_dialogue(wav,1,fallback,0,r->offset)==konami_text[r->voice]);
        assert(strcmp(konami_text[r->slot],konami_text[r->voice]));
        if(r->offset) assert(konami_dialogue(wav,1,fallback,r->hash,1)==konami_text[r->voice]);
    }
    assert(konami_dialogue("V_Maple_500.wav",1,fallback,0,0)==konami_text[4173]);
    assert(konami_dialogue("V_Leav_040.wav",1,fallback,0,0)==konami_text[4174]);
    for(i=1;i<KONAMI_SLOTS;i++) if(konami_pages[i].length) {
        const char *s=konami_text[i];
        unsigned lines=1,width=0;
        int previous_space=0;
        assert(*s);
        while(*s) {
            if(*s=='<') {
                if(!strncmp(s,"<color:0xffBBFDC2>",18)) { green++; s+=18; }
                else if(!strncmp(s,"<color:0xffacdae8>",18)) { blue++; s+=18; }
                else { assert(!strncmp(s,"<color:>",8)); resets++; s+=8; }
                continue;
            }
            assert(!previous_space || *s!=' ');
            previous_space=(*s==' ');
            assert(*s>=32 && *s<127);
            if(*s=='\\' && s[1]=='n') { lines++; width=0; s+=2; }
            else { width++; s++; }
            assert(lines<=3 && width<=42);
        }
    }
    assert(green==50 && blue==2 && resets==50);
    puts("PASS all visible spacing, Ur and Festival highlights, 52 colour commands, 50 resets and visible line widths");
    for(i=8;i<=12;i++) {
        char wav[32];
        sprintf(wav,"V_Anice_%03d.wav",i);
        assert(konami_dialogue(wav,1,fallback,0,0)==konami_text[102+i]);
    }
    for(i=0;i<g_nmap;i++) {
        const char *wav=g_map[i].wav;
        const char *result=konami_dialogue(wav,1,fallback,0,0);
        id=voice_lookup(wav,1,1)+1;
        if(!strcmp(wav,"V_Maple_500.wav")) id=4173;
        if(!strcmp(wav,"V_Leav_040.wav")) id=4174;
        if(!id || !konami_pages[id].length) {
            assert(result==fallback);
            continue;
        }
        assert(result==konami_text[id]);
        if(!seen[id]) { used++; seen[id]=1; }
        matched++;
    }
    printf("%d verified pages, %d distinct subtitle slots used by %d/%d map entries (both languages).\n",
           count,used,matched,g_nmap);
    assert(used>0 && matched>=used);

    return 0;
}
