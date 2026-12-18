/* Loose menu DDS overrides. Load on the game's render thread, never DllMain.
 * D3DX's default loader creates managed textures, which survive D3D9 Reset.
 * The game owns its original textures; we only substitute object pointers for
 * one draw and restore them afterwards, avoiding double releases on shutdown.
 */
typedef HRESULT (WINAPI *MenuLoadTexture)(void *,const char *,void **);
static MenuLoadTexture menu_load_texture;
static void *menu_asset_device,*menu_asset_bg,*menu_asset_en,*menu_asset_jp;
static int menu_assets_attempted;
static void menu_release_texture(void **texture)
{
    if(*texture) {
        void **vtable=*(void ***)*texture;
        ((ULONG (WINAPI *)(void *))vtable[2])(*texture);
        *texture=NULL;
    }
}
static int menu_asset_path(char *out,const char *name)
{
    if(!name[0] || strpbrk(name,"\\/:") || strstr(name,"..") ||
       lstrlenA(g_dir)+7+lstrlenA(name)>=MAX_PATH) return 0;
    lstrcpyA(out,g_dir); lstrcatA(out,"assets\\"); lstrcatA(out,name);
    return 1;
}
static void *menu_load_asset(void *device,const char *name)
{
    char path[MAX_PATH];
    void *texture=NULL;
    HRESULT hr;
    if(!menu_asset_path(path,name)) return NULL;
    hr=menu_load_texture(device,path,&texture);
    if(FAILED(hr)) {
        menu_release_texture(&texture);
        plog("# Menu texture unavailable: %s (HRESULT %08lX)\r\n",name,(unsigned long)hr);
    }
    return texture;
}
static void menu_resolve_loader(void)
{
    HMODULE module;
    if(!menu_load_texture) {
        /* This is already a dependency of the supported executable. */
        module=GetModuleHandleA("d3dx9_43.dll");
        if(module) menu_load_texture=(MenuLoadTexture)(void *)
            GetProcAddress(module,"D3DXCreateTextureFromFileA");
    }
}
static void menu_prepare_assets(void *device)
{
    if(!device) return;
    if(device!=menu_asset_device) {
        menu_release_texture(&menu_asset_bg);
        menu_release_texture(&menu_asset_en);
        menu_release_texture(&menu_asset_jp);
        menu_asset_device=device;
        menu_assets_attempted=0;
    }
    if(menu_assets_attempted) return;
    menu_assets_attempted=1; /* Missing files must not cause per-frame disk reads. */
    menu_resolve_loader();
    if(!menu_load_texture) { plog("# Menu DDS loader unavailable\r\n"); return; }
    menu_asset_bg=menu_load_asset(device,"w_option.dds");
    menu_asset_en=menu_load_asset(device,"voice_volume.dds");
    menu_asset_jp=menu_load_asset(device,"voice_volume_jp.dds");
}
static void *menu_voice_asset(int language)
{
    /* 408320 compares the platform language with "japanese"; 40833a stores
     * zero for Japanese and one for English at 55783c. */
    return language==0?menu_asset_jp:menu_asset_en;
}
