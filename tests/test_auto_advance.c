/* Test the actual x86 yield/resume stub plus ownership and completion gates.
 * Synthetic queue state is never passed to waveOut APIs. */
#include <assert.h>
#include <stdio.h>
#include "../main.c"

uint32_t test_route __asm__("_test_route");
void test_resume(void) __asm__("_test_resume");
void test_yield(void) __asm__("_test_yield");
__asm__(".text\n.globl _test_resume\n_test_resume:\n movl $1,_test_route\n ret\n"
        ".globl _test_yield\n_test_yield:\n movl $2,_test_route\n ret\n");
static uint32_t test_scene;
static uint32_t read_test_scene(void) { return test_scene; }

static void queued(void)
{
    g_playing=HeapAlloc(GetProcessHeap(),0,8);
    assert(g_playing);
    g_wave=(HWAVEOUT)1;
    g_wave_header.dwFlags=WHDR_INQUEUE;
}
static void cleanup(void)
{
    g_wave=NULL; /* discard synthetic handle before the real reset routine */
    stop_voice();
}
static void run_stub(uint32_t owner, uint32_t expected_pc, int hold)
{
    uint32_t value,flags;
    const uint32_t seed=0x87654321;
    test_route=0;
    __asm__ volatile("stc\n call _auto_stub\n pushfl\n popl %%edx"
                     : "=a"(value), "=d"(flags)
                     : "b"(owner), "0"(seed) : "ecx","memory");
    assert(test_route==(hold ? 2u : 1u));
    assert(value==(hold ? seed : expected_pc));
    assert(flags & 1); /* MOV and both detour paths preserve caller's flags */
}

int main(void)
{
    uint8_t script[0x1b8]={0};
    uint32_t owner=(uint32_t)script;
    unsigned i,exceptions=0;
    g_auto_enabled=1;
    g_auto_scene_reader=read_test_scene;
    g_auto_resume=(uint32_t)&test_resume;
    g_auto_yield=(uint32_t)&test_yield;
    assert(sizeof g_auto_boundaries/sizeof g_auto_boundaries[0]==90);
    for (i=0; i<90; ++i) {
        const AutoBoundary *b=&g_auto_boundaries[i];
        queued();
        test_scene=b->scene;
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,b->script);
        assert(g_auto_owner==owner);
        assert(!auto_should_hold(owner+4,b->boundary,b->scene));
        assert(!auto_should_hold(owner,b->boundary-1,b->scene));
        *(uint32_t *)(script+0x1b4)=b->boundary;
        g_voice_owner=owner;
        g_voiced_dialogue=1;
        if (b->key==0x0747395Du || b->key==0x73FD5375u) {
            uint32_t regs[10]={0};
            assert(b->scene==0x4A84A4FBu && b->offset==0x3EC && b->boundary==249);
            assert(voice_is_active() && g_auto_owner==owner);
            run_stub(owner,b->boundary,0);
            assert(!g_auto_owner && !g_voice_owner && !g_voiced_dialogue);
            regs[7]=1; regs[9]=owner;
            on_wait_result(regs);
            assert(voice_is_active());
            run_stub(owner,b->boundary,0);
            g_wave_header.dwFlags|=WHDR_DONE;
            assert(!voice_is_active());
            cleanup();
            exceptions++;
            continue;
        }
        run_stub(owner,b->boundary,1);
        assert(*(uint32_t *)(script+0x1b4)==b->boundary); /* no PC advance */
        g_paused=1;
        assert(auto_should_hold(owner,b->boundary,b->scene));
        g_paused=0;
        g_wave_header.dwFlags|=WHDR_DONE;
        run_stub(owner,b->boundary,0);
        assert(!g_auto_owner);
        cleanup();
    }
    {
        const AutoBoundary *b=&g_auto_boundaries[0];
        queued();
        /* Wrong text, scene, script, offset and disabled hook cannot arm. */
        auto_arm(owner,b->kind,b->key^1,b->offset,b->scene,b->script); assert(!g_auto_owner);
        auto_arm(owner,b->kind,b->key,b->offset,b->scene^1,b->script); assert(!g_auto_owner);
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,"talknpc"); assert(!g_auto_owner);
        auto_arm(owner,b->kind,b->key,b->offset+4,b->scene,b->script); assert(!g_auto_owner);
        g_auto_enabled=0;
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,b->script); assert(!g_auto_owner);
        g_auto_enabled=1;
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,b->script);
        g_wave=NULL;
        assert(!auto_should_hold(owner,b->boundary,b->scene^1));
        assert(!g_playing && !g_auto_owner); /* abandon old-scene voice */
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,b->script);
        assert(!g_auto_owner); /* missing audio never delays anything */
        queued();
        auto_arm(owner,b->kind,b->key,b->offset,b->scene,b->script);
        g_wave_header.dwFlags|=WHDR_DONE;
        assert(!auto_should_hold(owner,b->boundary-1,b->scene));
        assert(g_auto_owner); /* completion doesn't bypass the original timer */
        assert(!auto_should_hold(owner,b->boundary,b->scene));
        cleanup();
    }
    assert(exceptions==2);
    puts("PASS Isha in EN/JP, dismissal while playing, 88 unchanged waits and x86 resume flags");
    return 0;
}
