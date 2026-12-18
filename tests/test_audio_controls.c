#include <assert.h>
#include <stdio.h>
#include "../main.c"

static int focus_calls;
static void __cdecl fake_music_focus(int active)
{
    assert(active==focus_calls++);
    /* Simulate foreground polling before DirectSound has restarted. */
    assert(native_audio_inactive && g_paused);
    update_focus(1);
    assert(g_paused);
}

static LONG heard[2];
static void *buffers[2][16];
static int sets;
static HRESULT WINAPI fake_volume(void *buffer, LONG volume)
{
    heard[buffer == buffers[1]] = volume;
    ++sets;
    return 0;
}

int main(void)
{
    LONG value;
    int i;
    uint8_t streams[2][0x58] = {{0}};
    uint8_t *stream_ptrs[2] = {streams[0], streams[1]};
    void *vtable[16] = {0};
    DWORD start;
    {
        DuckRelease release={0};
        assert(duck_should_hold(&release,0,1,1,0));
        assert(!duck_should_hold(&release,1,1,0,0)); /* manual: no hold */
        assert(duck_should_hold(&release,2,1,1,1));
        assert(duck_should_hold(&release,3,1,0,1));
        assert(!duck_should_hold(&release,4,1,0,0)); /* toggle cancels hold */
        assert(!duck_should_hold(&release,5,1,0,1));
        assert(!duck_should_hold(&release,0,1,0,1));
        assert(duck_should_hold(&release,10,1,1,1));
        assert(duck_should_hold(&release,100,1,0,1));
        assert(duck_should_hold(&release,1199,1,0,1));
        assert(!duck_should_hold(&release,1200,1,0,1));
        assert(duck_should_hold(&release,1300,1,1,1));
        assert(duck_should_hold(&release,1400,1,0,1));
        assert(duck_should_hold(&release,1500,1,1,1));
        assert(duck_should_hold(&release,3000,1,0,1));
        assert(!duck_should_hold(&release,3001,0,0,1));
        assert(!duck_should_hold(&release,3002,1,0,1));
        assert(duck_should_hold(&release,0xffffff00u,1,1,1));
        assert(duck_should_hold(&release,0xffffff10u,1,0,1));
        assert(!duck_should_hold(&release,0xffffff10u+1100,1,0,1));
    }
    g_duck_target = -444;
    assert(advance_duck(0, 1, 100) == -444);
    assert(advance_duck(-444, 0, 500) == 0);
    g_duck_target = 0;
    assert(advance_duck(0, 1, 100) == 0);
    g_duck_target = -10000;
    assert(advance_duck(0, 1, 100) == -10000);
    g_duck_target = -194;
    assert(advance_duck(0, 1, 100) == -194);
    assert(advance_duck(-194, 0, 500) == 0);
    value = -194;
    for (i = 0; i < 24; ++i) { LONG next = advance_duck(value, 0, 20); assert(next >= value); value = next; }
    assert(value < 0);
    assert(advance_duck(value, 0, 20) == 0);
    assert(bgm_volume(1024, 1024, -194) == -194);
    assert(bgm_volume(512, 1024, -194) == -3194);
    assert(bgm_volume(1024, 512, -194) == -3194);

    /* Exercise the real music-stream walker against two fake DirectSound buffers. */
    vtable[15] = (void *)&fake_volume;
    for (i = 0; i < 2; ++i) {
        buffers[i][0] = vtable;
        *(uint32_t *)(streams[i] + 0x0c) = 1;
        *(void **)(streams[i] + 0x40) = buffers[i];
        *(int *)(streams[i] + 0x44) = i ? 512 : 1024;
    }
    g_duck_db = -194;
    apply_bgm_streams(stream_ptrs, 1024, g_duck_db);
    assert(sets == 2 && heard[0] == -194 && heard[1] == -3194);
    apply_bgm_streams(stream_ptrs, 512, g_duck_db); /* volume changes during voice */
    assert(heard[0] == -3194 && heard[1] == -4694);
    g_duck_db = 0;
    apply_bgm_streams(stream_ptrs, 512, g_duck_db);
    assert(heard[0] == -3000 && heard[1] == -4500);
    sets = 0;
    apply_bgm_streams(stream_ptrs, 512, g_duck_db);
    assert(!sets); /* no touching music once restoration completes */

    /* Real device: pausing retains a 200ms clip across a 450ms focus loss. */
    lstrcpyA(g_dir, "build\\");
    assert(play_clip("test_silence.wav"));
    native_audio_focus=fake_music_focus;
    sync_audio_focus(0);
    assert(g_paused && native_audio_inactive);
    update_focus(1);
    assert(g_paused);
    Sleep(450);
    sync_audio_focus(1);
    assert(!native_audio_inactive && focus_calls==2);
    assert(voice_is_active());
    update_focus(1);
    assert(!g_paused);
    start = GetTickCount();
    while (voice_is_active() && GetTickCount() - start < 3000) Sleep(10);
    assert(!voice_is_active());
    assert(play_clip("test_silence.wav"));
    update_focus(0);
    stop_voice();
    update_focus(1);
    assert(!g_wave && !g_playing && !g_paused);
    assert(!play_clip("missing.wav"));
    /* Compare the exact same silent workload with/without device parking. */
    for(int reuse=0;reuse<=1;reuse++) {
        HWAVEOUT first=NULL;
        if(reuse) { audio_wake=CreateEventA(NULL,FALSE,FALSE,NULL); assert(audio_wake); }
        start=GetTickCount();
        for(i=0;i<20;i++) {
            assert(play_clip("test_silence.wav"));
            if(reuse) {
                assert(WaitForSingleObject(audio_wake,0)==WAIT_OBJECT_0);
                if(!i) first=g_wave;
                assert(g_wave==first && !spare_wave);
            }
            stop_voice();
            assert(!g_wave && !g_playing && !g_paused);
            if(reuse) {
                assert(spare_wave==first);
                assert(WaitForSingleObject(audio_wake,0)==WAIT_OBJECT_0);
            }
        }
        printf("20 silent starts/stops, reuse=%d: %lu ms\n",reuse,GetTickCount()-start);
        if(reuse) {
            assert(expire_spare(spare_since+1999)==1);
            assert(expire_spare(spare_since+2000)==INFINITE && !spare_wave);
            CloseHandle(audio_wake); audio_wake=NULL;
        }
    }
    {
        uint8_t script[0x1b8] = {0};
        uint32_t args[4] = {135, 0, 0, 5}, stack[5] = {0}, regs[10] = {0};
        char log[1024] = {0};
        FILE *file;
        lstrcpyA((char *)script + 0x164, "StopAdol");
        *(uint32_t *)(script + 0x1b4) = 77;
        stack[4] = (uint32_t)"You'd better stay put in the village for a\\nwhile longer.";
        regs[1] = (uint32_t)args; regs[3] = (uint32_t)stack; regs[6] = (uint32_t)script;
        g_log = CreateFileA("build/test-hash.log", GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        assert(g_log != INVALID_HANDLE_VALUE);
        g_count = 401; /* must log beyond the former cap */
        on_say(regs);
        CloseHandle(g_log); g_log = INVALID_HANDLE_VALUE;
        file = fopen("build/test-hash.log", "rb"); assert(file);
        fread(log, 1, sizeof log - 1, file); fclose(file);
        assert(strstr(log, "SAY #402 hash=C4A5AB18 off=00000144 scene=00000000 script=StopAdol"));
        assert(strstr(log, "(no clip)"));
    }
    puts("PASS: native music focus ordering, pause/resume, paused dismissal, duck ramps, both music streams, volume changes, restoration");
    return 0;
}
