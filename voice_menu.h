/* Native options extension for the audited DX9 executable.
 * The two unused UI objects at +6c0/+76c let us use +614 as row nine and
 * move the selection highlight to +76c without enlarging the game object.
 * Original row IDs keep their meaning; visual/navigation order inserts ID 8
 * after SFX. A sidecar owns the fourth slider, never the game's gamma value.
 */
typedef struct { int word[13]; } MenuInput;
typedef void (__attribute__((thiscall)) *MenuVoid)(void *);
typedef void (__attribute__((thiscall)) *MenuUpdate)(void *, MenuInput, int *);
typedef void (__attribute__((thiscall)) *MenuSliderInit)(void *,int,int,int,int,int);
typedef void (__attribute__((thiscall)) *MenuRect)(void *,float,float,float,float,int,int);
typedef void (__attribute__((thiscall)) *MenuUV)(void *,float,float,float,float);
typedef void (__attribute__((thiscall)) *MenuText)(void *,const char *,unsigned);
typedef void *(__attribute__((thiscall)) *MenuCursor)(void *,void *,int);
static MenuVoid menu_init_native=(MenuVoid)0x41b4e0;
static MenuVoid menu_draw_native=(MenuVoid)0x41b340;
static MenuVoid menu_ui_init=(MenuVoid)0x4245d0;
static MenuVoid menu_ui_draw=(MenuVoid)0x425500;
static MenuVoid menu_slider_ctor=(MenuVoid)0x41f200;
static MenuVoid menu_slider_draw=(MenuVoid)0x41f310;
static MenuVoid menu_slider_reset=(MenuVoid)0x41f5e0;
static MenuUpdate menu_update_native=(MenuUpdate)0x41b940;
static MenuUpdate menu_slider_update=(MenuUpdate)0x41f340;
static MenuSliderInit menu_slider_init=(MenuSliderInit)0x41f220;
static MenuRect menu_rect=(MenuRect)0x424630;
static MenuUV menu_uv=(MenuUV)0x424860;
static MenuText menu_text=(MenuText)0x4248c0;
static MenuCursor menu_cursor_native=(MenuCursor)0x41bf20;
static uint32_t menu_slider[0x174/4], menu_label[0xac/4];
static int menu_ready, menu_saved_volume, menu_uv_table[18];
static uint32_t menu_actions[9];
static void *menu_owner;

/* These pure conversions are also tested independently of the game. */
static int menu_step(int row,int delta)
{
    static const int order[]={0,1,8,2,3,4,5,6,7};
    int pos=0,i;
    for(i=0;i<9;i++) if(order[i]==row) pos=i;
    pos=(pos+delta%9+9)%9;
    return order[pos];
}
static int menu_percent(int value)
{
    if(value<0) return 0;
    if(value>1024) return 100;
    return (value*100+512)/1024;
}
static void menu_set_volume(int percent)
{
    audio_lock();
    g_volume=percent;
    audio_unlock();
}
static void menu_save_volume(void)
{
    char path[MAX_PATH],value[16];
    if(g_volume==menu_saved_volume) return;
    lstrcpyA(path,g_dir); lstrcatA(path,"ys6voice.ini");
    wsprintfA(value,"%d",g_volume);
    if(WritePrivateProfileStringA("voice","volume",value,path))
        menu_saved_volume=g_volume;
    else plog("# Could not save voice volume (error %lu)\r\n",GetLastError());
}
static void menu_highlight(uint8_t *self)
{
    int row=*(int *)(self+4);
    float *r=(float *)(self+0xb4+row*0xac);
    menu_rect(self+0x76c,r[0],r[1],row==3?112.0f:r[2],r[3],2,0);
}
static void __attribute__((fastcall)) voice_menu_init(void *object,void *unused)
{
    uint8_t *self=object;
    static const int y[]={40,80,160,200,248,296,344,392,120};
    int i;
    (void)unused;
    menu_init_native(object);
    menu_owner=object;
    if(!menu_ready) {
        menu_slider_ctor(menu_slider);
        menu_ui_init(menu_label);
        menu_saved_volume=g_volume;
        menu_ready=1;
    }
    for(i=0;i<9;i++) {
        float *r=(float *)(self+0xb4+i*0xac);
        menu_rect(r,i==8?144.0f:r[0],(float)y[i],r[2],r[3],2,0);
    }
    /* Reinitialize only slider coordinates; retain the native gamma value. */
    for(i=0;i<3;i++) {
        uint8_t *s=self+0x8c8+i*0x174;
        menu_slider_init(s,*(int *)s,y[i],*(int *)(s+8),1024,0x19+i);
    }
    menu_slider_init(menu_slider,*(int *)(self+0xa3c),120,
                     (g_volume*1024+50)/100,1024,0x1f);
    menu_highlight(self);
}

static void __attribute__((fastcall)) voice_menu_gamma(void *self,void *unused,
                                                       MenuInput in,int *state)
{
    int local=*state;
    (void)unused;
    /* State 1b remains the outer game's normal slider mode. Only this local
     * dispatch uses 1f, so the outer menu never sees an unknown state. */
    if(menu_owner && *(int *)((uint8_t *)menu_owner+4)==8 && local==0x1b)
        local=-1;
    menu_slider_update(self,in,&local);
    if(local!=-1) *state=local;
}
static void __attribute__((fastcall)) voice_menu_update(void *self,void *unused,
                                                        MenuInput in,int *state)
{
    int local,editing;
    (void)unused;
    editing=menu_ready && *(int *)((uint8_t *)self+4)==8 && *state==0x1b;
    local=editing?0x1f:-1;
    if(menu_ready) {
        menu_slider_update(menu_slider,in,&local);
        menu_set_volume(menu_percent((int)menu_slider[2]));
        if(editing && local==0x18) {
            *state=0x18;
            /* Do not let the same cancel also close the options menu. */
            in.word[9]&=~0x4000;
            menu_save_volume();
        }
    }
    menu_update_native(self,in,state);
    if(editing && *state!=0x1b) menu_save_volume();
}
static void __attribute__((fastcall)) voice_menu_defaults(void *self,void *unused)
{
    (void)unused;
    menu_slider_reset(self);
    if(menu_ready) {
        menu_slider[2]=1024;
        menu_slider_reset(menu_slider);
        menu_set_volume(100);
        menu_save_volume();
    }
}
static void *__attribute__((fastcall)) voice_menu_cursor(void *self,void *unused,
                                                        void *out,int state)
{
    (void)unused;
    if(menu_ready && *(int *)((uint8_t *)self+4)==8 && state==0x1b) {
        memcpy(out,(uint8_t *)menu_slider+0x1c,16);
        *(float *)out+=10.0f; /* native slider cursor offset (52eb30) */
        return out;
    }
    return menu_cursor_native(self,out,state);
}
#include "menu_assets.h"

static void __attribute__((fastcall)) voice_menu_draw(void *object,void *unused)
{
    uint8_t *self=object,*row=self+0x614;
    float *r=(float *)row;
    float original_x=r[0],original_y=r[1];
    unsigned color=*(unsigned *)(row+0x28);
    int active=*(int *)(self+4)==8 && *(int *)self==3;
    void *label,*old_bg=*(void **)(self+0x68),*old_row=*(void **)(row+0x60);
    (void)unused;
    menu_prepare_assets(*(void **)0x5da320);
    label=menu_voice_asset(*(int *)0x55783c);
    if(menu_asset_bg) *(void **)(self+0x68)=menu_asset_bg;
    if(label) {
        *(void **)(row+0x60)=label;
        /* Offset only the DDS drawing; restore the row before input/hit tests. */
        r[0]=original_x+1.0f;
        r[1]=original_y+1.0f;
        /* Supplied 256x64 labels have their visible button in the top 32px. */
        menu_uv(row,0,0,1,0.5f);
    } else {
        /* Keep the working text label if an optional DDS is absent/broken. */
        menu_uv(row,active?0.5f:0.0f,0.125f,active?0.60f:0.10f,0.25f);
    }
    menu_draw_native(self);
    r[0]=original_x;
    r[1]=original_y;
    *(void **)(self+0x68)=old_bg;
    *(void **)(row+0x60)=old_row;
    if(!menu_ready || *(int *)self==4) return;
    menu_slider_draw(menu_slider);
    if(label) return;
    menu_rect(menu_label,r[0]+60,r[1]+4,256,32,2,0);
    menu_text(menu_label,"Voice Volume",color);
    /* The native confirmation shade is drawn last by the original routine.
     * Avoid painting the extra controls over that shade. */
    if(*(int *)self!=4) menu_ui_draw(menu_label);
}

int __attribute__((cdecl,noinline,used)) voice_menu_step(int row,int delta)
{ return menu_step(row,delta); }
void voice_menu_nav(void);
__asm__(".text\n.globl _voice_menu_nav\n_voice_menu_nav:\n"
        "pushl %ecx\npushl %edx\npushl %edx\npushl %eax\n"
        "call _voice_menu_step\naddl $8,%esp\npopl %edx\npopl %ecx\nret\n");

#include "voice_menu_patches.h"
