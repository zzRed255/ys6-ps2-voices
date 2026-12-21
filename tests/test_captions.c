/* Pass a US ISO directory and a new scratch folder. Stand-in indexes
 * simulate a previously completed audio import without writing 1.6 GB. */
#include <stdio.h>
#include <assert.h>
#include "../main.c"

static unsigned loads,releases;
static ULONG WINAPI release_test(void *self) { (void)self; releases++; return 0; }
static void *methods[]={NULL,NULL,(void *)release_test};
static void **resource=methods;
static HRESULT WINAPI load_test(void *device,const char *path,void **result)
{
    (void)device;
    loads++;
    if(!disc_exists(path)) return E_FAIL;
    *result=&resource;
    return S_OK;
}

static void scratch(const char *rel,int dir)
{
    char path[MAX_PATH];
    wsprintfA(path,"%s%s",g_dir,rel);
    if(dir) assert(CreateDirectoryA(path,NULL));
    else {
        FILE *f=fopen(path,"wb");
        assert(f && fputs("test",f)>=0 && !fclose(f));
    }
}

int main(int argc,char **argv)
{
    assert(argc==3);
    assert(GetFullPathNameA(argv[1],MAX_PATH,g_game_dir,NULL)<MAX_PATH-2);
    assert(GetFullPathNameA(argv[2],MAX_PATH,g_dir,NULL)<MAX_PATH-64);
    lstrcatA(g_game_dir,"\\"); lstrcatA(g_dir,"\\");
    assert(CreateDirectoryA(g_dir,NULL));
    scratch("voice",1); scratch("voice\\en",1); scratch("voice\\jp",1);
    scratch("voice\\en\\voices.idx",0); scratch("voice\\jp\\voices.idx",0);
    scratch("script",1); scratch(SCRIPT_FILE,0);
    assert(caption_missing()==ALL_CAPTIONS);
    assert(disc_import(0)==1 && !caption_missing());
    disc_seen_iso=0;
    assert(disc_import(0)==1 && !disc_seen_iso);
    menu_load_texture=load_test;
    void *dev=(void *)1,*orig=(void *)2;
    for(int i=100;i<160;i++) {
        char name[16],path[MAX_PATH];
        wsprintfA(name,"v%d",i);
        int hit=i<=107 || (i>=110 && i<=114) || i==140 || i==141 || (i>=150 && i<=157);
        for(int en=0;en<=1;en++) {
            preferred_english=en;
            konami_pictures=konami_enabled=0;
            assert(caption_select(dev,orig,name)==orig);
            konami_pictures=konami_enabled=1;
            assert(caption_select(dev,orig,name)==(hit?(void *)&resource:orig));
        }
        if(!hit) continue;
        wsprintfA(name,"V%d.DDS",i);
        assert(caption_select(dev,orig,name)==&resource);
        wsprintfA(path,"%sassets\\v%d.dds",g_dir,i);
        FILE *f=fopen(path,"rb");
        DWORD h[32];
        assert(f && fread(h,1,128,f)==128 && !fclose(f));
        assert(h[0]==0x20534444 && h[3]==(i>=110 && i<=114?512:64) && h[4]==(h[3]==512?1024:512));
    }
    assert(loads==CAPTION_COUNT && releases==CAPTION_COUNT-3);
    assert(caption_select(dev,orig,"t200a")==orig && caption_select(dev,orig,"v110.ddsx")==orig);
    char path[MAX_PATH];
    wsprintfA(path,"%sassets\\v110.dds",g_dir);
    assert(DeleteFileA(path));
    assert(caption_select(dev,orig,"v110")==orig && caption_select(dev,orig,"v110")==orig);
    assert(loads==CAPTION_COUNT+1);
    scratch("assets\\v140.dds",0);
    assert(disc_import(0)==1 && !caption_missing()); /* preserve custom 140 */
    DiscPlan *plan=calloc(1,sizeof *plan);
    assert(plan && disc_open(&plan->image));
    compare_buf=malloc(COMPARE_SIZE);
    assert(compare_buf);
    disc_mode=DISC_VERIFY;
    assert(caption_import(plan,ALL_CAPTIONS) && disc_changed==1 && !disc_missing);
    assert(plan->pictures==(1u<<caption_id("v140")));
    disc_mode=DISC_REPAIR;
    assert(caption_import(plan,plan->pictures) && disc_fixed==1);
    wsprintfA(path,"%sassets\\v140.dds.001.bak",g_dir);
    assert(disc_exists(path));
    disc_mode=DISC_VERIFY;
    disc_changed=0;
    assert(caption_import(plan,ALL_CAPTIONS) && !disc_changed && !disc_missing);
    CloseHandle(plan->image.file);
    free(plan); free(compare_buf);
    puts("PASS 23 images, upgrade, restart, four voice/script combinations, cache, fallback, repair and backup");
    return 0;
}
