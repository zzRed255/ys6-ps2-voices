/* Yield the owning interpreter at a known timed-caption boundary, never Sleep
 * the game thread. The existing timer runs before this instruction-fetch hook.
 * Normal button waits and unrelated scripts are absent from the pinned table. */
typedef struct {
    uint32_t kind, key, offset, scene, boundary;
    const char *script;
} AutoBoundary;
#include "auto_advance_table.h"

static void auto_arm(uint32_t owner, uint32_t kind, uint32_t key,
                     uint32_t offset, uint32_t scene, const char *script)
{
    unsigned i;
    if (!g_auto_enabled || !owner || !g_playing || !scene) return;
    for (i=0; i<sizeof g_auto_boundaries/sizeof g_auto_boundaries[0]; ++i) {
        const AutoBoundary *b = &g_auto_boundaries[i];
        if (b->kind==kind && b->key==key && b->offset==offset && b->scene==scene &&
            !lstrcmpiA(script,b->script)) {
            g_auto_owner=owner; g_auto_boundary=b->boundary; g_auto_scene=scene;
            g_auto_wait_logged=0;
            return;
        }
    }
}

/* Caller holds audio_lock. WHDR_DONE, not an estimated duration, releases the
 * extra wait. A paused clip remains active and therefore cannot be cut short. */
static int auto_should_hold(uint32_t owner, uint32_t pc, uint32_t scene)
{
    if (!g_auto_owner) return 0;
    if (scene != g_auto_scene) {
        stop_voice(); /* Scene changes abandon the old caption, not the new scene. */
        return 0;
    }
    if (owner != g_auto_owner || pc != g_auto_boundary) return 0;
    if (!voice_is_active()) {
        if (g_auto_wait_logged) plog("AUTO voice complete; script resumes\r\n");
        g_auto_owner=0; g_auto_wait_logged=0;
        return 0;
    }
    if (!g_auto_wait_logged) {
        plog("AUTO waiting for voice scene=%08X boundary=%08X\r\n",scene,0x24+pc*4);
        g_auto_wait_logged=1;
    }
    return 1;
}

int auto_gate(uint32_t owner) __asm__("_auto_gate");
static uint32_t (*g_auto_scene_reader)(void)=current_scene_hash;
int __attribute__((noinline,used)) auto_gate(uint32_t owner)
{
    int hold=0;
    audio_lock();
    if(tabula.owner && tabula.owner==owner && !tabula.next && !IsBadReadPtr((void *)owner,0x1b8))
        tabula_fetch(owner,*(uint32_t *)(owner+0x1b4));
    if (g_auto_owner && !IsBadReadPtr((void *)owner,0x1b8))
        hold=auto_should_hold(owner,*(uint32_t *)(owner+0x1b4),g_auto_scene_reader());
    audio_unlock();
    return hold;
}

uint32_t g_auto_resume __asm__("_g_auto_resume")=0x4916fc;
uint32_t g_auto_yield __asm__("_g_auto_yield")=0x493d67;
void auto_stub(void) __asm__("_auto_stub");
/* Entered by JMP, not CALL. Yield goes through the original function epilogue
 * without changing its PC. Continue replays the overwritten MOV exactly. */
__asm__(".text\n.globl _auto_stub\n_auto_stub:\n"
        "pushfl\n pushal\n pushl %ebx\n call _auto_gate\n addl $4,%esp\n"
        "testl %eax,%eax\n jnz 1f\n popal\n popfl\n"
        "movl 0x1b4(%ebx),%eax\n jmp *_g_auto_resume\n"
        "1:\n popal\n popfl\n jmp *_g_auto_yield\n");

static int install_auto_hook(void)
{
    uint8_t *site=(uint8_t *)0x4916f6;
    static const uint8_t expected[]={0x8b,0x83,0xb4,0x01,0,0,0x8b,0x4c,0x24,0x14};
    DWORD old,ignored;
    if (IsBadReadPtr(site,sizeof expected) || memcmp(site,expected,sizeof expected) ||
        !VirtualProtect(site,6,PAGE_EXECUTE_READWRITE,&old)) {
        plog("# auto-advance voice wait NOT installed (unexpected code or protection)\r\n");
        return 0;
    }
    site[0]=0xe9;
    *(int32_t *)(site+1)=(int32_t)((uint32_t)&auto_stub-(uint32_t)(site+5));
    site[5]=0x90;
    VirtualProtect(site,6,old,&ignored);
    FlushInstructionCache(GetCurrentProcess(),site,6);
    plog("# auto-advance voice wait INSTALLED\r\n");
    return 1;
}
