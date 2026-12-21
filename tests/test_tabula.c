/* Exercise both actual imported voice sets without playing sound or
 * writing game files. Only the device and picture renderer are simulated. */
#include <assert.h>
#include <stdio.h>
#include <windows.h>
#include <mmsystem.h>
static int queued;
static MMRESULT submit(WAVEHDR *h) {
    assert(h->lpData && h->dwBufferLength);
    h->dwFlags=WHDR_PREPARED|WHDR_INQUEUE;
    queued++;
    return 0;
}
static MMRESULT success(void) { return MMSYSERR_NOERROR; }
#define waveOutOpen(h,id,fmt,...) ((void)(fmt),*(h)=(HWAVEOUT)1,0)
#define waveOutPrepareHeader(...) 0
#define waveOutWrite(w,h,n) submit(h)
#define waveOutReset(...) success()
#define waveOutUnprepareHeader(...) success()
#define waveOutClose(...) ((void)0)
#include "../main.c"

static void __attribute__((thiscall)) show(void *s,const char *image,const float *xy)
{ (void)s; (void)image; (void)xy; }
static void __attribute__((thiscall)) hide(void *s,const char *image)
{ (void)s; (void)image; }

int main(int argc,char **argv)
{
    DWORD script[128]={0};
    uint32_t owner=(uint32_t)script;
    DWORD *pc=&script[0x1b4/4];
    char *name=(char *)script+0x164;
    int counts[2][5]={{4,4,5,5,5},{3,4,3,4,3}};
    assert(argc==2 && strlen(argv[1])<MAX_PATH-64);
    lstrcpyA(g_dir,argv[1]);
    g_orig_picture_show=show;
    g_orig_picture_hide=hide;
    g_auto_enabled=1;
    g_volume=100;
    for(int en=0;en<2;en++) {
        char path[MAX_PATH];
        wsprintfA(path,"%svoice\\%s\\voices.idx",g_dir,disc_lang[en]);
        FILE *f=fopen(path,"rb");
        imported_english=en;
        imported_count=disc_counts[en];
        assert(f && fread(imported_names,sizeof imported_names[0],imported_count,f)==imported_count);
        fclose(f);
        for(int i=0;i<5;i++) {
            char image[16];
            wsprintfA(image,"v11%d",i);
            wsprintfA(name,"SelTaburasu%d",i+1);
            *pc=7;
            on_picture_show(script,NULL,image,NULL);
            assert(tabula.owner==owner && !auto_gate(owner) && !g_wave);
            *pc=9;
            assert(!auto_gate(owner));
            for(int j=0;j<counts[en][i];j++) {
                char wav[32],file[MAX_PATH];
                int n=600+20*i+j;
                wsprintfA(wav,"V_Augus_%03d.wav",n);
                wsprintfA(file,"%svoice\\%s\\%s",g_dir,disc_lang[en],wav);
                BYTE *buf,*pcm;
                DWORD size;
                WAVEFORMATEX fmt;
                assert(tabula.next==n+1 && voice_is_active());
                assert(load_loose_path(file,&fmt,&buf,&pcm,&size));
                assert(size>=g_wave_header.dwBufferLength &&
                       !memcmp(pcm,g_wave_header.lpData,g_wave_header.dwBufferLength));
                HeapFree(GetProcessHeap(),0,buf);
                g_paused=1;
                tabula_poll();
                assert(tabula.next==n+1);
                g_paused=0;
                g_wave_header.dwFlags=WHDR_PREPARED|WHDR_DONE;
                tabula_poll();
            }
            assert(!g_wave && !tabula.owner && !auto_gate(owner) && !g_wave);
            on_picture_hide(script,NULL,image);
        }
    }
    assert(queued==40);
    *pc=7;
    on_picture_show(script,NULL,"v110",NULL); /* script still selects White */
    assert(!tabula.owner);
    on_picture_show(script,NULL,"V114.dds",NULL);
    *pc=9;
    assert(!auto_gate(owner) && g_wave);
    on_picture_hide(script,NULL,"v111");
    assert(g_wave);
    on_picture_hide(script,NULL,"v114");
    tabula_poll();
    assert(!g_wave && !tabula.owner && queued==41);
    puts("PASS 23 JP and 17 EN clips, PCM, delay, replay, pause, matching hide and cancellation");
    return 0;
}
