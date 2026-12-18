/* Exercise the actual configuration resources with inert dialog handlers:
 * native controls/layout, Apply/OK/Cancel, and preservation of other keys. */
#include <assert.h>
#include <stdio.h>
#include "../main.c"

static int forwarded_apply,forwarded_ok,forwarded_cancel,forwarded_scroll;
static INT_PTR CALLBACK inert(HWND w,UINT m,WPARAM a,LPARAM b)
{
    (void)w;(void)b;
    if(m==WM_HSCROLL) forwarded_scroll++;
    if(m==WM_COMMAND) {
        if(LOWORD(a)==500) forwarded_apply++;
        if(LOWORD(a)==501) forwarded_ok++;
        if(LOWORD(a)==502) forwarded_cancel++;
    }
    return FALSE;
}
static void set_volume(HWND sound,int value)
{
    SendDlgItemMessageA(sound,CFG_VOLUME,TBM_SETPOS,TRUE,value);
    SendMessageA(sound,WM_HSCROLL,TB_THUMBPOSITION,(LPARAM)GetDlgItem(sound,CFG_VOLUME));
}
int main(int argc,char **argv)
{
    HMODULE resources; HWND main,sound; RECT r,client; char value[100]; int id;
    INITCOMMONCONTROLSEX cc={sizeof cc,ICC_BAR_CLASSES|ICC_TAB_CLASSES};
    assert(argc==2 || argc==3); assert(InitCommonControlsEx(&cc));
    assert(GetFullPathNameA("build/config-test",MAX_PATH,g_dir,NULL));
    CreateDirectoryA(g_dir,NULL); lstrcatA(g_dir,"\\");
    lstrcpyA(g_config_ini,g_dir); lstrcatA(g_config_ini,"ys6voice.ini");
    assert(WritePrivateProfileStringA("voice","volume","84",g_config_ini));
    assert(WritePrivateProfileStringA("voice","Lower BGM volume during voices","true",g_config_ini));
    assert(WritePrivateProfileStringA("voice","BGM volume during voices","60",g_config_ini));
    assert(WritePrivateProfileStringA("voice","Proxy DLL","other.dll",g_config_ini));
    assert(WritePrivateProfileStringA("other","keep","untouched",g_config_ini));
    assert(WritePrivateProfileStringA("voice",KONAMI_KEY,NULL,g_config_ini));
    assert(WritePrivateProfileStringA("voice","Voice language",NULL,g_config_ini));
    assert(WritePrivateProfileStringA("voice","autoplay_speed","0.25",g_config_ini));
    assert(WritePrivateProfileStringA("voice","Enable logging","true",g_config_ini));
    resources=LoadLibraryExA(argv[1],NULL,LOAD_LIBRARY_AS_DATAFILE); assert(resources);
    main=CreateDialogParamA(resources,MAKEINTRESOURCEA(113),NULL,inert,0); assert(main);
    g_config_main_proc=(WNDPROC)SetWindowLongPtrA(main,GWLP_WNDPROC,(LONG_PTR)config_main_proc);
    assert(g_config_main_proc);g_config_main=main;
    HWND tabs=CreateWindowExA(0,WC_TABCONTROLA,"",WS_CHILD|WS_VISIBLE,0,0,600,370,main,(HMENU)2,resources,NULL);
    TCITEMA tab={0}; tab.mask=TCIF_TEXT; tab.pszText="Sound";
    assert(tabs && SendMessageA(tabs,TCM_INSERTITEMA,0,(LPARAM)&tab)==0);
    sound=CreateDialogParamA(resources,MAKEINTRESOURCEA(120),main,inert,0); assert(sound);
    assert(config_attach_sound(sound)); assert(!config_attach_sound(sound));
    assert(config_attach_mod() && !config_attach_mod() && TabCtrl_GetItemCount(tabs)==2);
    HWND mod=config_mod;
    TCITEMA name={0};
    name.mask=TCIF_TEXT; name.pszText=value; name.cchTextMax=sizeof value;
    assert(SendMessageA(tabs,TCM_GETITEMA,1,(LPARAM)&name) && !strcmp(value,"Voices Mod"));
    const char *labels[]={"Fast","Normal","Slow"};
    for(int k=0;k<3;k++){
        assert(SendDlgItemMessageA(mod,CFG_SPEED,CB_GETLBTEXT,k,(LPARAM)value)!=CB_ERR);
        assert(!strcmp(value,labels[k]));
    }
    RECT slider,pct;
    GetWindowRect(GetDlgItem(mod,CFG_VOLUME),&slider);
    GetWindowRect(GetDlgItem(mod,CFG_PERCENT),&pct);
    assert(pct.left>slider.right && pct.left-slider.right<slider.right-slider.left);
    printf("Voices Mod tab, presets and %ld px volume gap passed\n",pct.left-slider.right);
    assert(!GetDlgItem(sound,CFG_VOLUME) && GetDlgItem(mod,CFG_VERIFY));
    NMHDR note={tabs,2,TCN_SELCHANGE};
    TabCtrl_SetCurSel(tabs,1);
    SendMessageA(main,WM_NOTIFY,2,(LPARAM)&note);
    assert(GetWindowLongA(mod,GWL_STYLE)&WS_VISIBLE);
    assert(!(GetWindowLongA(sound,GWL_STYLE)&WS_VISIBLE));
    TabCtrl_SetCurSel(tabs,0);
    SendMessageA(main,WM_NOTIFY,2,(LPARAM)&note);
    assert(!(GetWindowLongA(mod,GWL_STYLE)&WS_VISIBLE));
    TabCtrl_SetCurSel(tabs,1);
    SendMessageA(main,WM_NOTIFY,2,(LPARAM)&note);
    assert(SendDlgItemMessageA(mod,CFG_VOLUME,TBM_GETPOS,0,0)==84);
    assert(IsDlgButtonChecked(mod,CFG_DUCK)==BST_CHECKED);
    { /* The recessed frame must leave as much room for bottom ticks as SFX. */
        RECT voice_client,native_client;
        GetClientRect(GetDlgItem(mod,CFG_VOLUME),&voice_client);
        GetClientRect(GetDlgItem(sound,1059),&native_client);
        assert(voice_client.right==native_client.right);
        assert(voice_client.bottom==native_client.bottom);
        assert(SendDlgItemMessageA(mod,CFG_VOLUME,TBM_GETNUMTICS,0,0)==11);
    }
    GetClientRect(mod,&client);
    for(id=CFG_LABEL;id<=CFG_DUCK;id++) {
        assert(GetDlgItem(mod,id)); GetWindowRect(GetDlgItem(mod,id),&r);
        MapWindowPoints(NULL,mod,(POINT *)&r,2);
        assert(r.left>=0 && r.top>=0 && r.right<=client.right && r.bottom<=client.bottom);
    }
    assert(!GetDlgItem(mod,6200) && !GetDlgItem(mod,6205));
    /* Native scale/position stay intact; percentages follow the native range
     * and native scroll notifications still reach the original handler. */
    for(id=1058;id<=1059;id++) {
        int label=id==1058?CFG_BGM_PERCENT:CFG_SFX_PERCENT;
        assert((GetWindowLongPtrA(GetDlgItem(sound,id),GWL_STYLE)&0xffff)==TBS_AUTOTICKS);
        SendDlgItemMessageA(sound,id,TBM_SETRANGE,TRUE,MAKELONG(0,255));
        SendDlgItemMessageA(sound,id,TBM_SETPOS,TRUE,128);
        SendMessageA(sound,WM_HSCROLL,TB_THUMBPOSITION,(LPARAM)GetDlgItem(sound,id));
        GetDlgItemTextA(sound,label,value,sizeof value);assert(!strcmp(value,"50%"));
        assert(SendDlgItemMessageA(sound,id,TBM_GETPOS,0,0)==128);
        assert(SendDlgItemMessageA(sound,id,TBM_GETRANGEMAX,0,0)==255);
        SendDlgItemMessageA(sound,id,TBM_SETPOS,TRUE,255);
        SendMessageA(sound,WM_SHOWWINDOW,TRUE,0);
        GetDlgItemTextA(sound,label,value,sizeof value);assert(!strcmp(value,"100%"));
        SendDlgItemMessageA(sound,id,TBM_SETPOS,TRUE,0);
        SendMessageA(sound,WM_HSCROLL,TB_ENDTRACK,(LPARAM)GetDlgItem(sound,id));
        GetDlgItemTextA(sound,label,value,sizeof value);assert(!strcmp(value,"0%"));
    }
    assert(forwarded_scroll==4);
    assert(SendDlgItemMessageA(mod,CFG_LANG,CB_GETCOUNT,0,0)==2);
    assert(SendDlgItemMessageA(mod,CFG_LANG,CB_GETCURSEL,0,0)==0);
    GetWindowRect(GetDlgItem(mod,CFG_LANG),&r);
    for(int k=0;k<4;k++) {
        RECT other,overlap;
        int ids[]={CFG_SCRIPT,CFG_VOLUME,CFG_DUCK,CFG_LANG_LABEL};
        GetWindowRect(GetDlgItem(mod,ids[k]),&other);
        assert(!IntersectRect(&overlap,&r,&other));
    }
    SendDlgItemMessageA(mod,CFG_LANG,CB_SETCURSEL,1,0);
    SendMessageA(mod,WM_COMMAND,MAKEWPARAM(CFG_LANG,CBN_SELCHANGE),0);
    assert(g_config_lang && !voice_language(g_config_ini));
    assert(IsDlgButtonChecked(mod,CFG_SCRIPT)==BST_UNCHECKED);
    SendDlgItemMessageA(mod,CFG_SCRIPT,BM_CLICK,0,0);
    assert(g_config_script && !konami_setting(g_config_ini));
    set_volume(mod,37);
    assert(GetPrivateProfileIntA("voice","volume",0,g_config_ini)==84);
    SendMessageA(main,WM_COMMAND,502,0); /* Cancel must not write. */
    assert(!konami_setting(g_config_ini));
    assert(!voice_language(g_config_ini));
    assert(forwarded_cancel==1 && GetPrivateProfileIntA("voice","volume",0,g_config_ini)==84);
    CheckDlgButton(mod,CFG_DUCK,BST_UNCHECKED);
    SendMessageA(mod,WM_COMMAND,MAKEWPARAM(CFG_DUCK,BN_CLICKED),(LPARAM)GetDlgItem(mod,CFG_DUCK));
    SendMessageA(main,WM_COMMAND,500,0);
    assert(konami_setting(g_config_ini));
    assert(voice_language(g_config_ini));
    assert(forwarded_apply==1 && GetPrivateProfileIntA("voice","volume",0,g_config_ini)==37);
    GetPrivateProfileStringA("voice","Lower BGM volume during voices","",value,sizeof value,g_config_ini);
    assert(!strcmp(value,"false"));
    set_volume(mod,0); SendMessageA(main,WM_COMMAND,501,0);
    assert(forwarded_ok==1 && GetPrivateProfileIntA("voice","volume",99,g_config_ini)==0);
    set_volume(mod,100); SendMessageA(main,WM_COMMAND,500,0);
    assert(GetPrivateProfileIntA("voice","volume",0,g_config_ini)==100);
    assert(GetPrivateProfileIntA("voice","BGM volume during voices",0,g_config_ini)==60);
    GetPrivateProfileStringA("voice","Proxy DLL","",value,sizeof value,g_config_ini);assert(!strcmp(value,"other.dll"));
    GetPrivateProfileStringA("other","keep","",value,sizeof value,g_config_ini);assert(!strcmp(value,"untouched"));
    assert(!GetDlgItem(mod,6214) && !GetDlgItem(mod,6215));
    assert(SendDlgItemMessageA(mod,CFG_SPEED,CB_GETCURSEL,0,0)==3);
    GetPrivateProfileStringA("voice","autoplay_speed","",value,sizeof value,g_config_ini);
    assert(!strcmp(value,"0.25"));
    for(int i=0;i<3;i++) {
        SendDlgItemMessageA(mod,CFG_SPEED,CB_SETCURSEL,i,0);
        EnableWindow(GetDlgItem(main,500),FALSE);
        SendMessageA(mod,WM_COMMAND,MAKEWPARAM(CFG_SPEED,CBN_SELCHANGE),0);
        assert(IsWindowEnabled(GetDlgItem(main,500)));
        assert(config_save()==1);
        GetPrivateProfileStringA("voice","autoplay_speed","",value,sizeof value,g_config_ini);
        assert(!strcmp(value,speeds[i]));
    }
    assert(SendDlgItemMessageA(mod,CFG_SPEED,CB_GETCOUNT,0,0)==3);
    SendDlgItemMessageA(mod,CFG_SPEED,CB_SETCURSEL,0,0);
    SendMessageA(main,WM_COMMAND,502,0);
    assert(GetPrivateProfileIntA("voice","autoplay_speed",0,g_config_ini)==2);
    assert(GetPrivateProfileIntA("voice","BGM volume during voices",0,g_config_ini)==60);
    GetPrivateProfileStringA("voice","Enable logging","",value,sizeof value,g_config_ini);
    assert(!strcmp(value,"true"));
    for(unsigned i=1;i<sizeof hints/sizeof hints[0];i++) {
        HWND child=GetDlgItem(mod,hints[i].id);
        assert(GetWindowRect(child,&r));
        SendMessageA(child,WM_MOUSEMOVE,0,MAKELPARAM(2,2));
        int use_auto=hints[i].id==CFG_AUTO || hints[i].id==CFG_SPEED;
        if((hints[i].id==CFG_SCRIPT || use_auto) && argc==3) {
            assert(shown_image==(use_auto?&autoplay_image:&comparison));
            assert(shown_image->bitmap && (GetWindowLongA(GetDlgItem(mod,CFG_COMPARISON),GWL_STYLE)&WS_VISIBLE));
            RECT a,b;
            GetWindowRect(GetDlgItem(mod,CFG_COMPARISON),&a);
            GetWindowRect(GetDlgItem(mod,CFG_HELP),&b);
            RECT top,lower;
            GetWindowRect(GetDlgItem(mod,CFG_HELP_TITLE),&top);
            GetWindowRect(GetDlgItem(mod,CFG_IMAGE_FRAME),&lower);
            assert(b.bottom<top.bottom && top.bottom<lower.top && lower.top<a.top);
            assert(a.bottom<lower.bottom && a.right>a.left+100);
            printf("Comparison %ld x %ld below caption with %ld px gap\n",a.right-a.left,a.bottom-a.top,a.top-b.bottom);
        } else if(hints[i].id!=CFG_SCRIPT && !use_auto)
            assert(!(GetWindowLongA(GetDlgItem(mod,CFG_COMPARISON),GWL_STYLE)&WS_VISIBLE));
        assert(GetWindowLongA(GetDlgItem(mod,CFG_IMAGE_FRAME),GWL_STYLE)&WS_VISIBLE);
        assert(GetWindowLongA(GetDlgItem(mod,CFG_HELP_TITLE),GWL_STYLE)&WS_VISIBLE);
        assert(!GetWindowTextLengthA(GetDlgItem(mod,CFG_IMAGE_FRAME)));
        RECT upper,lower,text;
        GetWindowRect(GetDlgItem(mod,CFG_HELP_TITLE),&upper);
        GetWindowRect(GetDlgItem(mod,CFG_IMAGE_FRAME),&lower);
        GetWindowRect(GetDlgItem(mod,CFG_HELP),&text);
        assert(upper.bottom<lower.top && upper.top<text.top && text.bottom<upper.bottom);
        GetDlgItemTextA(mod,CFG_HELP_TITLE,value,sizeof value);
        assert(!strcmp(value,hints[i].title));
        char help[512];
        GetDlgItemTextA(mod,CFG_HELP,help,sizeof help);
        assert(!strcmp(help,hints[i].body));
        HWND box=GetDlgItem(mod,CFG_HELP);
        RECT panel; GetClientRect(box,&panel);
        int height=panel.bottom;
        HDC dc=GetDC(box);
        HGDIOBJ font=SelectObject(dc,(HFONT)SendMessageA(box,WM_GETFONT,0,0));
        DrawTextA(dc,help,-1,&panel,DT_WORDBREAK|DT_CALCRECT|DT_NOPREFIX);
        assert(panel.bottom<=height);
        SelectObject(dc,font);
        ReleaseDC(box,dc);
    }
    puts("PASS all 7 hints, text bounds, 3 presets, custom delay and hidden INI keys");
    DestroyWindow(mod); assert(!config_mod);
    SetWindowLongPtrA(tabs,GWLP_WNDPROC,(LONG_PTR)config_tab_proc);
    TabCtrl_DeleteItem(tabs,1);
    assert(config_attach_mod()); mod=config_mod;
    assert(SendDlgItemMessageA(mod,CFG_SPEED,CB_GETCURSEL,0,0)==2);
    assert(SendDlgItemMessageA(mod,CFG_VOLUME,TBM_GETPOS,0,0)==100);
    assert(IsDlgButtonChecked(mod,CFG_DUCK)==BST_UNCHECKED);
    assert(IsDlgButtonChecked(mod,CFG_SCRIPT)==BST_CHECKED);
    assert(SendDlgItemMessageA(mod,CFG_LANG,CB_GETCURSEL,0,0)==1);
    SendDlgItemMessageA(mod,CFG_LANG,CB_SETCURSEL,0,0);
    SendMessageA(mod,WM_COMMAND,MAKEWPARAM(CFG_LANG,CBN_SELCHANGE),0);
    SendDlgItemMessageA(mod,CFG_SCRIPT,BM_CLICK,0,0);
    SendMessageA(main,WM_COMMAND,501,0);
    assert(!konami_setting(g_config_ini));
    assert(!voice_language(g_config_ini));
    set_volume(mod,25);DestroyWindow(main);assert(!g_config_main && !config_mod);
    assert(GetPrivateProfileIntA("voice","volume",0,g_config_ini)==100);
    config_read();g_config_volume=42;lstrcpyA(g_dir,"Z:\\not-a-real-drive\\");
    assert(!config_save()); assert(g_config_saved_volume==100);
    FreeLibrary(resources);
    puts("Config controls: layout, values, Apply, OK, Cancel/close, reopen, write failure and unrelated settings passed.");
    return 0;
}
