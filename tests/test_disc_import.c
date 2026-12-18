/* Integration test with a private ISO and writable scratch directory.
 * Use a test ps2 folder containing only a copy of the map on first run. */
#include <assert.h>
#include <stdio.h>
#include "../main.c"

int main(int argc,char **argv)
{
    DiscImage disc;
    char ini[MAX_PATH],name[40];
    assert(argc==3);
    assert(GetFullPathNameA(argv[1],MAX_PATH,g_game_dir,NULL)<MAX_PATH-2);
    assert(GetFullPathNameA(argv[2],MAX_PATH,g_dir,NULL)<MAX_PATH-64);
    lstrcatA(g_game_dir,"\\");
    lstrcatA(g_dir,"\\");
    wsprintfA(ini,"%sys6voice.ini",g_dir);
    assert(!disc_exists(ini));
    assert(!disc_audio_name("..\\BAD.wav") && !disc_audio_name("X.exe"));
    assert(disc_import(0)==1 && disc_import(0)==1);
    assert(disc_open(&disc));
    load_map();
    assert(g_nmap>8000);
    for(int en=0;en<2;en++) {
        DWORD pos=0,missing=0;
        assert(WritePrivateProfileStringA("voice","Voice language",en?"en":"jp",ini));
        disc_select();
        assert(imported_count==disc_counts[en] && imported_english==en);
        for(unsigned i=1;i<=imported_count;i++) {
            BYTE h[48],*raw,*a,*b,*storage;
            DWORD length,asize,bsize;
            WAVEFORMATEX fmt,ref;
            DiscExtent e=disc.voices[en];
            assert(disc_read(&disc,e.pos+pos,h,48));
            length=min(be32(h+12),e.size-pos-48);
            raw=malloc(length);
            assert(raw && disc_read(&disc,e.pos+pos+48,raw,length));
            assert(decode_adpcm(raw,length,be32(h+16),&ref,&a,&asize));
            sprintf(name,en?"en_ps2_%05u.wav":"ps2_%05u.wav",i);
            assert(load_voice_audio(name,&fmt,&storage,&b,&bsize));
            assert(asize==bsize && fmt.nSamplesPerSec==ref.nSamplesPerSec && !memcmp(a,b,asize));
            HeapFree(GetProcessHeap(),0,a);
            HeapFree(GetProcessHeap(),0,storage);
            free(raw);
            pos=(pos+48+length+2047)&~2047u;
        }
        for(int i=0;i<g_nmap;i++) {
            int idx=voice_lookup(g_map[i].wav,en,1);
            if(idx<0) {
                printf("Unmapped %s\n",g_map[i].wav);missing++;
                assert(en && (!_stricmp(g_map[i].wav,"V_Leav_040.wav") ||
                       !_stricmp(g_map[i].wav,"V02_Toksa_043.wav") ||
                       !_stricmp(g_map[i].wav,"V_Maple_500.wav")));
            } else assert((unsigned)idx<imported_count);
        }
        for(int i=0;i<18;i++) assert(voice_lookup(g_texture_voices[i].wav,en,1)>=0);
        printf("%s: %u PCM comparisons passed, %lu unmapped rows\n",disc_lang[en],imported_count,missing);
    }
    CloseHandle(disc.file);
    assert(DeleteFileA(ini));
    return 0;
}
