#include <assert.h>
#include <stdio.h>
#include "../main.c"

static int native_count,last_id;
static void __cdecl native_effect(int id,int level)
{
    assert(level==1024);
    last_id=id;
    native_count++;
}
static void *draw_object;
static int feedback_count,feedback_volume=1024,expected_sample=10000;
static int fake_sfx_volume(void) { return feedback_volume; }
static BOOL WINAPI fake_feedback(LPCSTR path,HMODULE module,DWORD flags)
{
    assert(!module);
    if(!path) { assert(!flags);return TRUE; }
    assert(flags==(SND_MEMORY|SND_ASYNC|SND_NODEFAULT));
    assert(!memcmp(path,"RIFF",4));
    assert(*(const int16_t *)(path+44)==(int16_t)(expected_sample*read_auto_sfx_gain(feedback_volume)));
    ++feedback_count;return TRUE;
}
static void __cdecl fake_draw(void *context,void *object)
{ assert(context==(void *)7);draw_object=object; }

int main(void)
{
    ReadAutoState s={0};DWORD t;
    g_orig_sound=native_effect;
    read_auto_play_sound=fake_feedback;
    read_auto_get_sfx_volume=fake_sfx_volume;
    lstrcpyA(g_dir,"build\\auto-feedback\\");
    CreateDirectoryA("build\\auto-feedback",NULL);
    CreateDirectoryA("build\\auto-feedback\\assets",NULL);
    {
        uint8_t wav[46]={0};FILE *f;
        memcpy(wav,"RIFF",4);*(DWORD *)(wav+4)=38;memcpy(wav+8,"WAVEfmt ",8);
        *(DWORD *)(wav+16)=16;*(WORD *)(wav+20)=1;*(WORD *)(wav+22)=1;
        *(DWORD *)(wav+24)=22050;*(DWORD *)(wav+28)=44100;
        *(WORD *)(wav+32)=2;*(WORD *)(wav+34)=16;
        memcpy(wav+36,"data",4);*(DWORD *)(wav+40)=2;*(int16_t *)(wav+44)=10000;
        f=fopen("build/auto-feedback/assets/auto_sound.wav","wb");assert(f);
        assert(fwrite(wav,1,sizeof wav,f)==sizeof wav);fclose(f);
    }
    {
        uint8_t wav[46];FILE *f=fopen("build/auto-feedback/assets/auto_sound.wav","rb");
        assert(f && fread(wav,1,sizeof wav,f)==sizeof wav);fclose(f);
        *(int16_t *)(wav+44)=5000;
        f=fopen("build/auto-feedback/assets/auto_sound_off.wav","wb");assert(f);
        assert(fwrite(wav,1,sizeof wav,f)==sizeof wav);fclose(f);
    }
    {
        char ini[MAX_PATH],value[32];
        lstrcpyA(ini,g_dir);lstrcatA(ini,"ys6voice.ini");
        DeleteFileA(ini);
        read_auto_load(ini);assert(!read_auto_state.enabled);
        read_auto_save(0,0);assert(GetFileAttributesA(ini)==INVALID_FILE_ATTRIBUTES);
        WritePrivateProfileStringA("voice","autoplay_speed","0.5",ini);
        read_auto_save(0,1);read_auto_state.enabled=0;
        read_auto_load(ini);assert(read_auto_state.enabled);
        GetPrivateProfileStringA("voice","autoplay_speed","",value,sizeof value,ini);
        assert(!strcmp(value,"0.5"));
        read_auto_save(1,0);read_auto_load(ini);assert(!read_auto_state.enabled);
    }
    read_auto_feedback(0,0);assert(!feedback_count);
    read_auto_feedback(0,1);assert(feedback_count==1);
    read_auto_feedback(1,1);assert(feedback_count==1);
    feedback_volume=512;expected_sample=5000;
    read_auto_feedback(1,0);assert(feedback_count==2);
    assert(read_auto_sfx_gain(512)>0.031 && read_auto_sfx_gain(512)<0.032);
    feedback_volume=0;
    read_auto_feedback(0,1);assert(feedback_count==2 && !read_auto_sound_buffer);
    feedback_volume=1024;
    assert(!native_count);
    assert(DeleteFileA("build/auto-feedback/assets/auto_sound.wav"));
    read_auto_feedback(0,1);assert(native_count==1 && last_id==3);
    read_auto_feedback(1,0);assert(native_count==1 && feedback_count==3);
    assert(DeleteFileA("build/auto-feedback/assets/auto_sound_off.wav"));
    feedback_volume=512;
    read_auto_feedback(1,0);assert(native_count==2 && last_id==1);
    read_auto_feedback(0,1);assert(native_count==3 && last_id==3);
    read_auto_feedback(1,1);assert(native_count==3);
    feedback_volume=0;
    read_auto_feedback(1,0);assert(native_count==3);
    puts("PASS native on/off IDs, gain, mute, no repeated sounds, mixed and custom overrides");
    assert(read_auto_marker_highlight(0)==0xff000000u);
    assert(read_auto_marker_highlight(128)==0xff555510u);
    assert(read_auto_marker_highlight(256)==read_auto_marker_highlight(0));
    assert(read_auto_marker_highlight(127)==read_auto_marker_highlight(129));
    {
        uint8_t w[0x2b6]={0};
        *(float *)(w+0x284)=1;
        assert(!read_auto_marker_alpha(w,0)); /* scrolling: no native dot */
        *(uint32_t *)(w+0x2a4)=1;
        assert(read_auto_marker_alpha(w,0)==12);
        *(uint32_t *)(w+0x2a4)=21;
        assert(read_auto_marker_alpha(w,0)==252);
        *(uint32_t *)(w+0x2a4)=22;
        assert(read_auto_marker_alpha(w,0)==255);
        assert(!read_auto_marker_alpha(w,1));
        w[0x2b5]=1;assert(!read_auto_marker_alpha(w,0));w[0x2b5]=0;
        w[0x2b1]=1;assert(!read_auto_marker_alpha(w,0));w[0x2b1]=0;
        *(float *)(w+0x284)=0.5f;
        assert(read_auto_marker_alpha(w,0)==127);
    }
    set_autoplay_speed("0.125");
    assert(g_autoplay_ms==125 && g_duck_release_ms==138);
    s.enabled=1;
    assert(!read_auto_step(&s,0,1,1,0,0,0));
    assert(!read_auto_step(&s,124,1,1,0,0,0));
    assert(read_auto_step(&s,125,1,1,0,0,0));
    set_autoplay_speed("nan");assert(g_autoplay_ms==1000);
    set_autoplay_speed("-1");assert(g_autoplay_ms==1000);
    set_autoplay_speed("1junk");assert(g_autoplay_ms==1000);
    set_autoplay_speed("0");assert(g_autoplay_ms==0);
    set_autoplay_speed("1");s=(ReadAutoState){0};
    assert(!read_auto_step(&s,0,1,1,0,0,0));assert(!s.enabled);
    assert(!read_auto_step(&s,1,1,0,0,1,1));assert(s.enabled);
    /* A held button never repeatedly toggles; voice and scroll both gate time. */
    for(t=100;t<2000;t+=100) assert(!read_auto_step(&s,t,1,0,0,1,1));
    assert(s.enabled);
    for(t=2000;t<4000;t+=100) assert(!read_auto_step(&s,t,1,1,1,0,0));
    for(t=4000;t<5000;t+=100) assert(!read_auto_step(&s,t,1,1,0,0,0));
    assert(read_auto_step(&s,5000,1,1,0,0,0));
    /* Unvoiced page: one second after scrolling, no audio needed. */
    for(t=5100;t<6100;t+=100) assert(!read_auto_step(&s,t,1,1,0,0,0));
    assert(read_auto_step(&s,6100,1,1,0,0,0));
    assert(!read_auto_step(&s,6200,1,1,0,1,1));assert(!s.enabled);
    assert(!read_auto_step(&s,6300,1,1,0,0,0));
    assert(!read_auto_step(&s,6400,1,1,0,1,1));assert(s.enabled);
    assert(!read_auto_step(&s,6500,0,1,0,0,0));
    assert(!read_auto_step(&s,50000,1,1,0,0,0)); /* no background catch-up */
    for(t=50100;t<51000;t+=100) assert(!read_auto_step(&s,t,1,1,0,0,0));
    assert(read_auto_step(&s,51000,1,1,0,0,0));
    /* Owner reset and choices cannot inherit an almost-expired timer. */
    read_auto_state=s;read_auto_state.timing=1;
    read_auto_begin(123,456);assert(!read_auto_state.timing);
    read_auto_finish(321);assert(read_auto_owner==123);
    read_auto_finish(123);assert(!read_auto_owner);
    read_auto_classify_page(0,"...");assert(!read_auto_state.unvoiced);
    s=(ReadAutoState){0};s.enabled=1;s.unvoiced=read_auto_state.unvoiced;
    g_autoplay_ms=125;
    assert(!read_auto_step(&s,0,1,1,0,0,0));
    assert(!read_auto_step(&s,124,1,1,0,0,0));
    assert(read_auto_step(&s,125,1,1,0,0,0));
    read_auto_classify_page(0,"Wait...");assert(read_auto_state.unvoiced);
    read_auto_classify_page(1,"Wait...");assert(!read_auto_state.unvoiced);
    read_auto_classify_page(0,"No voice here.");assert(read_auto_state.unvoiced);
    s=(ReadAutoState){0};s.enabled=1;s.unvoiced=read_auto_state.unvoiced;
    for(t=0;t<500;t+=100) assert(!read_auto_step(&s,t,1,1,0,0,0));
    assert(read_auto_step(&s,500,1,1,0,0,0)); /* 0.125 seconds * 4 */
    g_autoplay_ms=1000;s.unvoiced=0;
    /* DWORD clock wrap is handled by unsigned elapsed arithmetic. */
    s.enabled=1;s.timing=0;s.special_held=0;
    for(t=0;t<1000;t+=100) assert(!read_auto_step(&s,0xffffff00u+t,1,1,0,0,0));
    assert(read_auto_step(&s,0xffffff00u+1000,1,1,0,0,0));
    /* Live game alternates logic and render-only updates. The old wrapper
     * treated each render-only frame as a pause, so it never reached 1 sec. */
    s=(ReadAutoState){0};s.enabled=1;
    for(t=0;t<1000;t+=10)
        assert(!read_auto_tick(&s,t,1,(t%20)==0,1,0,0,0));
    assert(read_auto_tick(&s,1000,1,1,1,0,0,0));
    assert(!read_auto_tick(&s,1020,1,1,1,0,0,0));
    assert(s.timing);
    assert(!read_auto_tick(&s,1030,0,0,1,0,0,0));
    assert(!s.timing); /* Focus loss resets even on a render-only update. */
    assert(!read_auto_tick(&s,1040,1,1,1,0,0,0));
    assert(!read_auto_tick(&s,3000,1,0,1,0,0,0));
    assert(!read_auto_tick(&s,3020,1,1,1,0,0,0));
    assert(s.ready_since==3020); /* Long logic stall cannot auto-dismiss. */
    {
        uint8_t owner[0x20c]={0},window[0x540]={0},other[0x540]={0};
        *(uint32_t *)window=0x533b64;
        *(void **)(owner+0x208)=window;
        read_auto_begin((uint32_t)owner,0);
        assert(read_auto_owns(window));assert(!read_auto_owns(other));
        *(uint32_t *)window=0x533000; /* choice/non-text window */
        assert(!read_auto_owns(window));
        read_auto_finish((uint32_t)owner);assert(!read_auto_owns(window));
        read_auto_state.enabled=0;read_auto_native_draw=fake_draw;
        read_auto_draw((void *)7,window);assert(draw_object==window);
    }
    puts("PASS: auto toggle, held input, voice/scroll gates, unvoiced lines, pause/focus, page reset and clock wrap");
    return 0;
}
