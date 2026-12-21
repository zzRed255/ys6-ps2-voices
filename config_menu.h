/* Native Voices Mod tab for config_dx9.exe. No game EXE/resources are
 * modified on disk. IDs 113/120 and 500/501 are from its dialog resources;
 * validate the existing controls before extending an unfamiliar build. */
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>

static int g_config_host;
static HWND g_config_main, g_config_sound;
static WNDPROC g_config_main_proc, g_config_sound_proc;
static int g_config_volume, g_config_duck, g_config_saved_volume, g_config_saved_duck;
static int g_config_lang,g_config_saved_lang;
static int g_config_script, g_config_saved_script;
static char g_config_ini[MAX_PATH];
enum { CFG_LABEL=6201, CFG_VOLUME, CFG_PERCENT, CFG_DUCK, CFG_BGM_PERCENT=6206, CFG_SFX_PERCENT, CFG_SCRIPT, CFG_LANG_LABEL, CFG_LANG, CFG_VERIFY,
       CFG_AUTO, CFG_SPEED, CFG_SPEED_LABEL=6218, CFG_HELP, CFG_HELP_TITLE, CFG_COMPARISON, CFG_IMAGE_FRAME };
#define CFG_ATTACH (WM_APP+427)
static HWND config_mod,config_tabs;
static WNDPROC config_tab_proc;
static int config_index,config_native,config_busy;
static int config_attach_mod(void);
static int saved_auto,saved_speed;
static const char *const speeds[]={"0.5","1","2"};

static void config_autoplay(HWND w)
{
    char value[64],*end;
    GetPrivateProfileStringA("voice","autoplay","false",value,sizeof value,g_config_ini);
    saved_auto=!lstrcmpiA(value,"true") || !lstrcmpiA(value,"yes") || !lstrcmpA(value,"1");
    CheckDlgButton(w,CFG_AUTO,saved_auto);
    GetPrivateProfileStringA("voice","autoplay_speed","1",value,sizeof value,g_config_ini);
    double seconds=strtod(value,&end);
    while(*end==' ' || *end=='\t') end++;
    if(end==value || *end || !isfinite(seconds) || seconds<0 || seconds>600) seconds=1;
    saved_speed=seconds==0.5?0:seconds==1?1:seconds==2?2:3;
    SendDlgItemMessageA(w,CFG_SPEED,CB_ADDSTRING,0,(LPARAM)"Fast");
    SendDlgItemMessageA(w,CFG_SPEED,CB_ADDSTRING,0,(LPARAM)"Normal");
    SendDlgItemMessageA(w,CFG_SPEED,CB_ADDSTRING,0,(LPARAM)"Slow");
    /* Preserve an existing custom INI value until a preset is chosen. */
    if(saved_speed==3) SendDlgItemMessageA(w,CFG_SPEED,CB_ADDSTRING,0,(LPARAM)"Custom (INI)");
    SendDlgItemMessageA(w,CFG_SPEED,CB_SETCURSEL,saved_speed,0);
}

static int config_extra(void)
{
    if(!config_mod) return 1;
    int on=IsDlgButtonChecked(config_mod,CFG_AUTO)==BST_CHECKED;
    int speed=(int)SendDlgItemMessageA(config_mod,CFG_SPEED,CB_GETCURSEL,0,0);
    if(on==saved_auto && speed==saved_speed) return 1;
    if(!disc_folder(g_dir)) return 0;
    if(on!=saved_auto) {
        if(!WritePrivateProfileStringA("voice","autoplay",on?"true":"false",g_config_ini)) return 0;
        saved_auto=on;
    }
    if(speed>=0 && speed<3 && speed!=saved_speed) {
        if(!WritePrivateProfileStringA("voice","autoplay_speed",speeds[speed],g_config_ini)) return 0;
        if(saved_speed==3) SendDlgItemMessageA(config_mod,CFG_SPEED,CB_DELETESTRING,3,0);
        saved_speed=speed;
    }
    return 1;
}
typedef HWND (WINAPI *ConfigCreateDialog)(HINSTANCE,LPCSTR,HWND,DLGPROC,LPARAM);
static ConfigCreateDialog g_config_create;

static void config_read(void)
{
    char value[32];
    lstrcpyA(g_config_ini,g_dir); lstrcatA(g_config_ini,"ys6voice.ini");
    g_config_volume=(int)GetPrivateProfileIntA("voice","volume",100,g_config_ini);
    if(g_config_volume<0) g_config_volume=0;
    if(g_config_volume>100) g_config_volume=100;
    GetPrivateProfileStringA("voice","Lower BGM volume during voices","true",value,sizeof value,g_config_ini);
    g_config_duck=lstrcmpiA(value,"false") && lstrcmpiA(value,"0") && lstrcmpiA(value,"no");
    g_config_saved_lang=g_config_lang=voice_language(g_config_ini);
    g_config_saved_script=g_config_script=konami_setting(g_config_ini);
    g_config_saved_volume=g_config_volume; g_config_saved_duck=g_config_duck;
}

static int config_save(void)
{
    char value[16];
    int extra=config_extra();
    if(extra!=1) return extra;
    if(g_config_volume==g_config_saved_volume && g_config_duck==g_config_saved_duck &&
       g_config_script==g_config_saved_script && g_config_lang==g_config_saved_lang) return 1;
    /* Write only edited keys so external changes survive Apply. */
    if(!CreateDirectoryA(g_dir,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return 0;
    if(g_config_lang!=g_config_saved_lang) {
        if(!WritePrivateProfileStringA("voice","Voice language",g_config_lang?"en":"jp",g_config_ini)) return 0;
        g_config_saved_lang=g_config_lang;
    }
    if(g_config_script!=g_config_saved_script) {
        if(!WritePrivateProfileStringA("voice",KONAMI_KEY,g_config_script?"true":"false",g_config_ini)) return 0;
        g_config_saved_script=g_config_script;
    }
    if(g_config_volume!=g_config_saved_volume) {
        wsprintfA(value,"%d",g_config_volume);
        if(!WritePrivateProfileStringA("voice","volume",value,g_config_ini)) return 0;
        g_config_saved_volume=g_config_volume;
    }
    if(g_config_duck!=g_config_saved_duck) {
        if(!WritePrivateProfileStringA("voice","Lower BGM volume during voices",g_config_duck?"true":"false",g_config_ini)) return 0;
        g_config_saved_duck=g_config_duck;
    }
    return 1;
}

static LRESULT CALLBACK config_main_proc(HWND w,UINT m,WPARAM a,LPARAM b)
{
    WNDPROC original=g_config_main_proc;
    if(m==CFG_ATTACH) { config_attach_mod(); return 0; }
    if(config_busy && (m==WM_CLOSE || m==WM_COMMAND || m==WM_NOTIFY)) return 0;
    if(m==WM_NOTIFY && config_mod && b && ((NMHDR *)b)->hwndFrom==config_tabs) {
        NMHDR *note=(NMHDR *)b;
        int selected=TabCtrl_GetCurSel(config_tabs);
        /* The native handler indexes a fixed array for every tab it counts.
         * Never forward the extra index, even on focus notifications. */
        if(selected==config_index) {
            if(note->code==TCN_SELCHANGE) {
                for(HWND page=GetWindow(w,GW_CHILD);page;page=GetWindow(page,GW_HWNDNEXT)) {
                    char cls[32];
                    GetClassNameA(page,cls,sizeof cls);
                    if(page!=config_mod && !strcmp(cls,"#32770")) ShowWindow(page,SW_HIDE);
                }
                SetWindowPos(config_mod,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW|SWP_NOACTIVATE);
            }
            return 0;
        }
        if(note->code==TCN_SELCHANGE) ShowWindow(config_mod,SW_HIDE);
        config_native++;
        LRESULT reply=CallWindowProcA(original,w,m,a,b);
        config_native--;
        return reply;
    }
    if(m==WM_COMMAND && HIWORD(a)==BN_CLICKED && (LOWORD(a)==500 || LOWORD(a)==501)) {
        int result=config_mod?config_save():1;
        if(!result) {
            MessageBoxA(w,"Could not save ps2\\ys6voice.ini. Check that the game folder is writable.","Ys VI Voice Settings",MB_OK|MB_ICONERROR);
            return 0; /* Leave the window and unsaved controls available. */
        }
    }
    if(m==WM_NCDESTROY) g_config_main=NULL;
    return CallWindowProcA(original,w,m,a,b);
}

/* Read native ranges rather than assuming the game's slider scale is 0..100.
 * These labels are display-only; the original handler still owns BGM/SFX. */
static void config_native_percent(HWND w,int slider_id,int label_id)
{
    HWND slider=GetDlgItem(w,slider_id);
    int lo=(int)SendMessageA(slider,TBM_GETRANGEMIN,0,0);
    int hi=(int)SendMessageA(slider,TBM_GETRANGEMAX,0,0);
    int pos=(int)SendMessageA(slider,TBM_GETPOS,0,0);
    int percent=hi>lo?(int)(((long long)pos-lo)*100+(hi-lo)/2)/(hi-lo):0;
    char text[16];
    if(percent<0) percent=0;
    if(percent>100) percent=100;
    wsprintfA(text,"%d%%",percent);SetDlgItemTextA(w,label_id,text);
    SendMessageA(slider,TBM_SETTICFREQ,hi-lo>=10?(hi-lo)/10:1,0);
}

static LRESULT CALLBACK config_sound_proc(HWND w,UINT m,WPARAM a,LPARAM b)
{
    WNDPROC original=g_config_sound_proc;
    if(m==WM_NCDESTROY) g_config_sound=NULL;
    {
        LRESULT result=CallWindowProcA(original,w,m,a,b);
        /* Refresh after native initialization/tab activation and after its
         * original scroll handler, preserving its audio/save behavior. */
        if(m==WM_HSCROLL || (m==WM_SHOWWINDOW && a)) {
            config_native_percent(w,1058,CFG_BGM_PERCENT);
            config_native_percent(w,1059,CFG_SFX_PERCENT);
        }
        return result;
    }
}

static HWND config_control(HWND parent,const char *cls,const char *text,DWORD style,
                           int id,int x,int y,int width,int height)
{
    RECT r={x,y,x+width,y+height}; HWND control;
    MapDialogRect(parent,&r);
    control=CreateWindowExA(0,cls,text,WS_CHILD|WS_VISIBLE|style,r.left,r.top,r.right-r.left,r.bottom-r.top,
                           parent,(HMENU)(INT_PTR)id,GetModuleHandleA(NULL),NULL);
    if(control) SendMessageA(control,WM_SETFONT,SendMessageA(parent,WM_GETFONT,0,0),TRUE);
    return control;
}

/* The worker owns its progress window. Keep the launcher repainting while
 * it is disabled, without processing a second repair or closing mid-write. */
static DWORD WINAPI config_scan(void *arg)
{
    return disc_run((int)(INT_PTR)arg,1)==1;
}

static void config_verify(void)
{
    char text[512];
    int quit=0;
    if(config_busy) return;
    config_busy=1;
    EnableWindow(g_config_main,FALSE);
    for(int mode=DISC_VERIFY;mode<=DISC_REPAIR;mode++) {
        DWORD result=0;
        HANDLE thread=CreateThread(NULL,0,config_scan,(void *)(INT_PTR)mode,0,NULL);
        if(!thread) { MessageBoxA(NULL,"Cannot start verification.","Ys VI",MB_OK); break; }
        while(MsgWaitForMultipleObjects(1,&thread,FALSE,INFINITE,QS_ALLINPUT)==WAIT_OBJECT_0+1) {
            MSG msg;
            while(PeekMessageA(&msg,NULL,0,0,PM_REMOVE)) {
                if(msg.message==WM_QUIT) { quit=1; continue; }
                TranslateMessage(&msg); DispatchMessageA(&msg);
            }
        }
        WaitForSingleObject(thread,INFINITE);
        GetExitCodeThread(thread,&result);
        CloseHandle(thread);
        if(!result) {
            MessageBoxA(g_config_main,disc_error,"PS2 file check incomplete",MB_ICONWARNING);
            break;
        }
        if(mode==DISC_REPAIR) {
            wsprintfA(text,"Restored %d files. Any replaced files have numbered .bak copies beside them.",disc_fixed);
            MessageBoxA(g_config_main,text,"Repair complete",MB_ICONINFORMATION);
        } else if(!disc_missing && !disc_changed) {
            MessageBoxA(g_config_main,"Both voice packs (8,388 clips), both indexes, 23 English pictures and the Konami script match the US disc.","Verification complete",MB_ICONINFORMATION);
            break;
        } else {
            wsprintfA(text,"%d missing files and %d changed files.\r\n\r\nRestore all differences from the ISO? Custom replacements will be backed up as numbered .bak files before replacement. Close the game first.\r\n\r\nChoose No to leave all files untouched.",disc_missing,disc_changed);
            if(quit || MessageBoxA(g_config_main,text,"Verify / Repair",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES) break;
        }
    }
    disc_release(); /* Also release a pending plan on No or worker failure. */
    EnableWindow(g_config_main,TRUE);
    SetActiveWindow(g_config_main);
    config_busy=0;
    if(quit) PostQuitMessage(0);
}

/* Native static labels often pass mouse messages through to the dialog.
 * Check actual control bounds so the label and its control share one hint. */
static const struct { int id; const char *title,*body; } hints[]={
    {0,"Help","Point to a setting or select it with Tab to see what it does."},
    {CFG_LANG,"Voice language","Choose Japanese or English voices. This does not change the text or pictures."},
    {CFG_VOLUME,"Voice volume","Adjust voice volume independently of music and sound effects. This also updates the in-game slider."},
    {CFG_SCRIPT,"Konami English script","Use Konami's English dialogue, tabulae and Alma and Napishtim captions with either voice language."},
    {CFG_DUCK,"Lower BGM volume during voices","Lower the music volume while a voice is playing."},
    {CFG_AUTO,"Autoplay dialogue","Automatically advances to the next line. Press the \"Use Special\" button to toggle it on the fly in-game."},
    {CFG_SPEED,"Autoplay speed","Set the delay after speech and text finish."},
    {CFG_VERIFY,"Verify / Repair","Check voices and dialogue against the US PS2 ISO beside the launcher. Repairs require confirmation and back up changed files."}
};
static int hint_index(int id)
{
    if(id==CFG_LANG_LABEL) id=CFG_LANG;
    if(id==CFG_LABEL || id==CFG_PERCENT) id=CFG_VOLUME;
    if(id==CFG_SPEED_LABEL) id=CFG_SPEED;
    for(unsigned i=1;i<sizeof hints/sizeof hints[0];i++) if(hints[i].id==id) return (int)i;
    return 0;
}
static RECT image_box;
static int hint_shown;
typedef struct { HBITMAP bitmap; int attempted,width,height; } HintImage;
static HintImage comparison,autoplay_image;
static HintImage *shown_image;

/* Decode once per launcher session. Cache only the scaled bitmap, releasing
 * the PNG immediately so it can be replaced while the launcher is open. */
static void load_preview(HintImage *image)
{
    GdiplusStartupInput input={1,NULL,FALSE,FALSE};
    ULONG_PTR token;
    GpImage *source=NULL;
    GpBitmap *scaled=NULL;
    GpGraphics *gc=NULL;
    UINT width,height;
    WCHAR file[MAX_PATH];
    const WCHAR *names[]={L"assets\\comparison.png",L"assets\\script-comparison.png"};
    if(image==&autoplay_image) { names[0]=L"assets\\auto-preview.png"; names[1]=NULL; }
    int boxw=image_box.right-image_box.left,maxh=image_box.bottom-image_box.top;
    image->attempted=1;
    if(boxw<=0 || maxh<=0 || GdiplusStartup(&token,&input,NULL)!=Ok) return;
    for(int i=0;i<2 && names[i];i++) {
        int n=MultiByteToWideChar(CP_ACP,0,g_dir,-1,file,MAX_PATH);
        if(!n || n+lstrlenW(names[i])>MAX_PATH) break;
        lstrcatW(file,names[i]);
        if(GdipLoadImageFromFile(file,&source)==Ok) break;
        source=NULL;
    }
    if(!source || GdipGetImageWidth(source,&width)!=Ok || GdipGetImageHeight(source,&height)!=Ok ||
       !width || !height || width>16384 || height>16384) goto done;
    int x=boxw,y=MulDiv(boxw,height,width);
    if(y>maxh) { y=maxh; x=MulDiv(y,width,height); }
    if(x<1 || y<1 || GdipCreateBitmapFromScan0(x,y,0,PixelFormat32bppRGB,NULL,&scaled)!=Ok ||
       GdipGetImageGraphicsContext((GpImage *)scaled,&gc)!=Ok) goto done;
    GdipSetInterpolationMode(gc,InterpolationModeHighQualityBicubic);
    GdipSetPixelOffsetMode(gc,PixelOffsetModeHalf);
    if(GdipDrawImageRectI(gc,source,0,0,x,y)!=Ok) goto done;
    GdipDeleteGraphics(gc); gc=NULL;
    if(GdipCreateHBITMAPFromBitmap(scaled,&image->bitmap,0xffffffff)!=Ok) goto done;
    image->width=x;
    image->height=y;
done:
    if(gc) GdipDeleteGraphics(gc);
    if(scaled) GdipDisposeImage((GpImage *)scaled);
    if(source) GdipDisposeImage(source);
    GdiplusShutdown(token);
}

static void show_hint(HWND w,int index)
{
    if(hint_shown==index || config_busy) return;
    hint_shown=index;
    int id=hints[index].id;
    HintImage *image=id==CFG_SCRIPT?&comparison:
        (id==CFG_AUTO || id==CFG_SPEED)?&autoplay_image:NULL;
    /* Both autoplay controls share a single bitmap. Switching between them
     * only changes the caption and avoids a visible redraw of the image. */
    if(image!=shown_image) {
        HWND picture=GetDlgItem(w,CFG_COMPARISON);
        if(image && !image->attempted) load_preview(image);
        ShowWindow(picture,SW_HIDE);
        HBITMAP old=(HBITMAP)SendMessageA(picture,STM_SETIMAGE,IMAGE_BITMAP,
                                          (LPARAM)(image?image->bitmap:NULL));
        if(old && old!=comparison.bitmap && old!=autoplay_image.bitmap) DeleteObject(old);
        if(image && image->bitmap) {
            MoveWindow(picture,(image_box.left+image_box.right-image->width)/2,
                       (image_box.top+image_box.bottom-image->height)/2,
                       image->width,image->height,FALSE);
            ShowWindow(picture,SW_SHOWNOACTIVATE);
        }
        shown_image=image;
        InvalidateRect(w,&image_box,TRUE);
    }
    SetDlgItemTextA(w,CFG_HELP_TITLE,hints[index].title);
    SetDlgItemTextA(w,CFG_HELP,hints[index].body);
}

/* The host shows the page with SetWindowPos, so WM_SHOWWINDOW is not
 * guaranteed. React to child events directly, including keyboard focus. */
static LRESULT CALLBACK hint_proc(HWND child,UINT msg,WPARAM a,LPARAM b,UINT_PTR key,DWORD_PTR index)
{
    if(msg==WM_MOUSEMOVE || msg==WM_SETCURSOR || msg==WM_SETFOCUS)
        show_hint(GetParent(child),(int)index);
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(child,hint_proc,key);
    return DefSubclassProc(child,msg,a,b);
}

static INT_PTR CALLBACK config_mod_proc(HWND w,UINT m,WPARAM a,LPARAM b)
{
    if(m==WM_MOUSEMOVE) {
        POINT point={(short)LOWORD(b),(short)HIWORD(b)};
        ClientToScreen(w,&point);
        for(HWND child=GetWindow(w,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
            RECT bounds;
            int index=hint_index(GetDlgCtrlID(child));
            if(index && GetWindowRect(child,&bounds) && PtInRect(&bounds,point)) {
                show_hint(w,index);
                break;
            }
        }
    }
    if(m==WM_DESTROY && config_mod==w) {
        HBITMAP old=(HBITMAP)SendDlgItemMessageA(w,CFG_COMPARISON,STM_SETIMAGE,IMAGE_BITMAP,0);
        if(old && old!=comparison.bitmap && old!=autoplay_image.bitmap) DeleteObject(old);
        if(comparison.bitmap) DeleteObject(comparison.bitmap);
        if(autoplay_image.bitmap) DeleteObject(autoplay_image.bitmap);
        comparison=autoplay_image=(HintImage){0};
        shown_image=NULL;
        hint_shown=0;
    }
    if(m==WM_NCDESTROY && config_mod==w) config_mod=NULL;
    if(m==WM_COMMAND && LOWORD(a)==CFG_VERIFY && HIWORD(a)==BN_CLICKED) {
        config_verify(); return TRUE;
    }
    if(m==WM_COMMAND && w==config_mod &&
       ((LOWORD(a)==CFG_AUTO && HIWORD(a)==BN_CLICKED) ||
        (LOWORD(a)==CFG_SPEED && HIWORD(a)==CBN_SELCHANGE)))
        EnableWindow(GetDlgItem(g_config_main,500),TRUE);
    if(m==WM_HSCROLL && (HWND)b==GetDlgItem(w,CFG_VOLUME)) {
        char text[16];
        g_config_volume=(int)SendDlgItemMessageA(w,CFG_VOLUME,TBM_GETPOS,0,0);
        wsprintfA(text,"%d%%",g_config_volume); SetDlgItemTextA(w,CFG_PERCENT,text);
        EnableWindow(GetDlgItem(g_config_main,500),TRUE);
        return TRUE; /* Native sound handler only understands its own two sliders. */
    }
    if(m==WM_COMMAND && LOWORD(a)==CFG_LANG && HIWORD(a)==CBN_SELCHANGE) {
        int selected=(int)SendDlgItemMessageA(w,CFG_LANG,CB_GETCURSEL,0,0);
        if(selected==0 || selected==1) {
            g_config_lang=selected;
            EnableWindow(GetDlgItem(g_config_main,500),TRUE);
        }
        return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==CFG_SCRIPT && HIWORD(a)==BN_CLICKED) {
        g_config_script=IsDlgButtonChecked(w,CFG_SCRIPT)==BST_CHECKED;
        EnableWindow(GetDlgItem(g_config_main,500),TRUE);
        return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(a)==CFG_DUCK && HIWORD(a)==BN_CLICKED) {
        g_config_duck=IsDlgButtonChecked(w,CFG_DUCK)==BST_CHECKED;
        EnableWindow(GetDlgItem(g_config_main,500),TRUE);
        return TRUE;
    }
    return FALSE;
}

static LRESULT CALLBACK config_tabs_proc(HWND w,UINT m,WPARAM a,LPARAM b)
{
    if(m==TCM_GETITEMCOUNT && config_native) return config_index;
    return CallWindowProcA(config_tab_proc,w,m,a,b);
}

static int config_attach_mod(void)
{
    /* Build an empty child dialog and use the native page bounds. */
    struct { DLGTEMPLATE dlg; WORD menu,cls,caption,points; WCHAR face[16]; } page={
        {WS_CHILD|DS_CONTROL|DS_SETFONT,WS_EX_CONTROLPARENT,0,0,0,402,190},
        0,0,0,8,L"MS Shell Dlg"};
    RECT r;
    TCITEMA item={0};
    HWND w,slider;
    char text[16];
    if(config_mod || !g_config_sound || !g_config_main || strlen(g_dir)+16>=MAX_PATH) return 0;
    config_tabs=FindWindowExA(g_config_main,NULL,WC_TABCONTROLA,NULL);
    if(!config_tabs || (config_index=TabCtrl_GetItemCount(config_tabs))<1) return 0;
    w=CreateDialogIndirectParamA(GetModuleHandleA(NULL),&page.dlg,g_config_main,config_mod_proc,0);
    if(!w) return 0;
    GetWindowRect(g_config_sound,&r);
    MapWindowPoints(NULL,g_config_main,(POINT *)&r,2);
    SetWindowPos(w,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE);
    config_read();
    #define GROUP(title,x,y,width,h) config_control(w,"BUTTON",title,BS_GROUPBOX,-1,x,y,width,h)
    #define CHECK(title,id,x,y,width) config_control(w,"BUTTON",title,BS_AUTOCHECKBOX|WS_TABSTOP,id,x,y,width,12)
    #define LABEL(title,x,y,width) config_control(w,"STATIC",title,SS_CENTERIMAGE,-1,x,y,width,14)
    /* Stack the labels to preserve the native slider width and give the
     * comparison most of the page. Limit the right edge to the host client
     * because the launcher's child page can extend past its parent. */
    RECT host,units={0,0,400,200};
    GetClientRect(g_config_main,&host);
    MapDialogRect(w,&units);
    int available=min(r.right,host.right)-r.left;
    int right=max(395,min(485,MulDiv(available,400,units.right)-6));
    GROUP("Voices and dialogue",5,4,139,107);
    config_control(w,"STATIC","Voice la&nguage",SS_CENTERIMAGE,CFG_LANG_LABEL,12,15,122,12);
    config_control(w,"COMBOBOX","",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,CFG_LANG,12,28,125,60);
    config_control(w,"STATIC","Voice &volume",SS_CENTERIMAGE,CFG_LABEL,12,46,87,12);
    slider=config_control(w,TRACKBAR_CLASSA,"Voice Volume",WS_TABSTOP|TBS_AUTOTICKS,CFG_VOLUME,12,59,76,17);
    config_control(w,"STATIC","",SS_CENTERIMAGE|SS_LEFT,CFG_PERCENT,94,60,37,14);
    CHECK("Use &Konami English script",CFG_SCRIPT,12,79,128);
    CHECK("&Lower BGM volume during voices",CFG_DUCK,12,94,130);
    GROUP("Autoplay",5,114,139,52);
    CHECK("&Autoplay dialogue",CFG_AUTO,12,125,125);
    config_control(w,"STATIC","&Speed",SS_CENTERIMAGE,CFG_SPEED_LABEL,12,142,34,14);
    config_control(w,"COMBOBOX","",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,CFG_SPEED,48,142,89,82);
    config_control(w,"BUTTON","&Verify / Repair PS2 files...",WS_TABSTOP,CFG_VERIFY,5,171,139,20);
    /* Both frames stay in place as the pointer moves. Measure the longest
     * wrapped hint once so the top frame also fits larger system fonts. */
    HWND frame=config_control(w,"STATIC","",SS_ETCHEDFRAME,CFG_IMAGE_FRAME,150,40,right-150,151);
    HWND picture=config_control(w,"STATIC","",SS_BITMAP,CFG_COMPARISON,156,43,1,1);
    HWND title=config_control(w,"BUTTON","Help",BS_GROUPBOX,CFG_HELP_TITLE,150,4,right-150,34);
    HWND body=config_control(w,"STATIC",hints[0].body,SS_LEFT|SS_NOPREFIX,CFG_HELP,156,15,right-162,19);
    if(!picture || !frame || !title || !body) { DestroyWindow(w); return 0; }
    ShowWindow(picture,SW_HIDE);
    RECT bounds;
    GetClientRect(body,&bounds);
    HDC dc=GetDC(body);
    HFONT font=(HFONT)SelectObject(dc,(HFONT)SendMessageA(body,WM_GETFONT,0,0));
    int extra=0;
    for(unsigned i=0;i<sizeof hints/sizeof hints[0];i++) {
        RECT text=bounds;
        DrawTextA(dc,hints[i].body,-1,&text,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
        extra=max(extra,text.bottom+1-bounds.bottom);
    }
    SelectObject(dc,font);
    ReleaseDC(body,dc);
    HWND parts[]={frame,title,body};
    for(int i=0;i<3;i++) {
        RECT rect;
        GetWindowRect(parts[i],&rect);
        MapWindowPoints(NULL,w,(POINT *)&rect,2);
        if(i==0) rect.top+=extra;
        else rect.bottom+=extra;
        MoveWindow(parts[i],rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,FALSE);
        if(i==0) image_box=rect;
        if(i==2) { image_box.left=rect.left; image_box.right=rect.right; }
    }
    InflateRect(&image_box,0,-max(3,MulDiv(3,units.bottom,200)));
    LABEL("Apply or OK saves settings for the next game launch. Repair takes effect immediately.",8,195,right-10);
    #undef GROUP
    #undef CHECK
    #undef LABEL
    for(int id=CFG_LABEL;id<=CFG_HELP_TITLE;id++) {
        if(id==6205 || id==CFG_BGM_PERCENT || id==CFG_SFX_PERCENT || (id>CFG_SPEED && id<CFG_SPEED_LABEL)) continue;
        if(!GetDlgItem(w,id)) { DestroyWindow(w); return 0; }
    }
    HWND native=GetDlgItem(g_config_sound,1059);
    GetWindowRect(native,&r);
    SetWindowLongPtrA(slider,GWL_EXSTYLE,GetWindowLongPtrA(native,GWL_EXSTYLE));
    SetWindowPos(slider,NULL,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    SendMessageA(slider,TBM_SETRANGE,TRUE,MAKELONG(0,100));
    SendMessageA(slider,TBM_SETTICFREQ,10,0);
    SendMessageA(slider,TBM_SETPOS,TRUE,g_config_volume);
    wsprintfA(text,"%d%%",g_config_volume); SetDlgItemTextA(w,CFG_PERCENT,text);
    SendDlgItemMessageA(w,CFG_LANG,CB_ADDSTRING,0,(LPARAM)"Japanese");
    SendDlgItemMessageA(w,CFG_LANG,CB_ADDSTRING,0,(LPARAM)"English");
    SendDlgItemMessageA(w,CFG_LANG,CB_SETCURSEL,g_config_lang,0);
    CheckDlgButton(w,CFG_DUCK,g_config_duck);
    CheckDlgButton(w,CFG_SCRIPT,g_config_script);
    config_autoplay(w);
    item.mask=TCIF_TEXT;
    item.pszText="Voices Mod";
    config_tab_proc=(WNDPROC)SetWindowLongPtrA(config_tabs,GWLP_WNDPROC,(LONG_PTR)config_tabs_proc);
    if(!config_tab_proc || SendMessageA(config_tabs,TCM_INSERTITEMA,config_index,(LPARAM)&item)!=config_index) {
        if(config_tab_proc) SetWindowLongPtrA(config_tabs,GWLP_WNDPROC,(LONG_PTR)config_tab_proc);
        DestroyWindow(w); return 0;
    }
    config_mod=w;
    for(HWND child=GetWindow(w,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
        int index=hint_index(GetDlgCtrlID(child));
        if(index) SetWindowSubclass(child,hint_proc,1,index);
    }
    return 1;
}

static int config_attach_sound(HWND w)
{
    char cls[40];
    int i;
    if(g_config_sound || !g_config_main || GetParent(w)!=g_config_main || !GetDlgItem(w,1050)) return 0;
    for(i=1058;i<=1059;i++) {
        if(!GetClassNameA(GetDlgItem(w,i),cls,sizeof cls) || lstrcmpiA(cls,TRACKBAR_CLASSA)) return 0;
    }
    config_control(w,"STATIC","",0,CFG_BGM_PERCENT,156,47,30,8);
    config_control(w,"STATIC","",0,CFG_SFX_PERCENT,156,67,30,8);
    g_config_sound_proc=(WNDPROC)SetWindowLongPtrA(w,GWLP_WNDPROC,(LONG_PTR)config_sound_proc);
    if(!g_config_sound_proc) return 0;
    g_config_sound=w;
    /* Match Voice's trackbar style, retaining native windows, ranges, values,
     * enabled state, IDs and event routing. */
    for(i=1058;i<=1059;i++) {
        HWND slider=GetDlgItem(w,i);
        LONG_PTR style=GetWindowLongPtrA(slider,GWL_STYLE);
        SetWindowLongPtrA(slider,GWL_STYLE,(style & ~(LONG_PTR)0xffff)|TBS_AUTOTICKS);
        SetWindowPos(slider,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        InvalidateRect(slider,NULL,TRUE);
    }
    config_native_percent(w,1058,CFG_BGM_PERCENT);
    config_native_percent(w,1059,CFG_SFX_PERCENT);
    /* The host still has to position the pages and fill in native labels. */
    PostMessageA(g_config_main,CFG_ATTACH,0,0);
    return 1;
}

static HWND WINAPI config_create_dialog(HINSTANCE instance,LPCSTR name,HWND parent,DLGPROC proc,LPARAM param)
{
    HWND w=g_config_create(instance,name,parent,proc,param);
    if(!w || instance!=GetModuleHandleA(NULL) || !IS_INTRESOURCE(name)) return w;
    if((ULONG_PTR)name==113 && !g_config_main && GetDlgItem(w,500) && GetDlgItem(w,501) && GetDlgItem(w,502)) {
        g_config_main_proc=(WNDPROC)SetWindowLongPtrA(w,GWLP_WNDPROC,(LONG_PTR)config_main_proc);
        if(g_config_main_proc) g_config_main=w;
    } else if((ULONG_PTR)name==120) config_attach_sound(w);
    return w;
}

static int install_config_menu(void)
{
    /* Patch the host's import slot, not USER32 itself. Other DLLs and dialogs
     * are unaffected. This runs during attach; no windows or threads are
     * created while the Windows loader lock is held. */
    BYTE *base=(BYTE *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt=(IMAGE_NT_HEADERS *)(base+dos->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *imp;
    DWORD rva=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if(!rva) return 0;
    for(imp=(IMAGE_IMPORT_DESCRIPTOR *)(base+rva);imp->Name;imp++) {
        IMAGE_THUNK_DATA *name,*slot;
        if(lstrcmpiA((char *)(base+imp->Name),"USER32.dll") || !imp->OriginalFirstThunk) continue;
        name=(IMAGE_THUNK_DATA *)(base+imp->OriginalFirstThunk);
        slot=(IMAGE_THUNK_DATA *)(base+imp->FirstThunk);
        for(;name->u1.AddressOfData;name++,slot++) {
            IMAGE_IMPORT_BY_NAME *entry; DWORD old,ignored;
            if(IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            entry=(IMAGE_IMPORT_BY_NAME *)(base+name->u1.AddressOfData);
            if(strcmp((char *)entry->Name,"CreateDialogParamA")) continue;
            if(!VirtualProtect(&slot->u1.Function,sizeof slot->u1.Function,PAGE_READWRITE,&old)) return 0;
            g_config_create=(ConfigCreateDialog)(ULONG_PTR)slot->u1.Function;
            slot->u1.Function=(ULONG_PTR)config_create_dialog;
            VirtualProtect(&slot->u1.Function,sizeof slot->u1.Function,old,&ignored);
            return 1;
        }
    }
    return 0;
}

