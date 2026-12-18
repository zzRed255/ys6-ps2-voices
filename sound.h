/* Resolve the 32-bit Windows implementation by absolute system path.
 * This is called from exports only, outside process attachment. */
static HMODULE original;
static INIT_ONCE system_once=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK resolve_system(PINIT_ONCE once,void *arg,void **out)
{
    char path[MAX_PATH];
    UINT len=GetSystemDirectoryA(path,MAX_PATH);
    (void)once;(void)arg;(void)out;
    if(!len || len>=MAX_PATH-16) return FALSE;
    lstrcatA(path,"\\dsound.dll");
    original=LoadLibraryA(path);
    return original!=NULL;
}
static FARPROC system_export(const char *name)
{
    return InitOnceExecuteOnce(&system_once,resolve_system,NULL,NULL)?GetProcAddress(original,name):NULL;
}

/* DirectSound enumeration or creation normally precedes the title screen.
 * First playback also goes through this gate if native audio is disabled. */
static INIT_ONCE voice_once=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK voice_start(PINIT_ONCE once,void *arg,void **out)
{
    (void)once;(void)arg;(void)out;
    disc_import(1);
    disc_select();
    InitOnceExecuteOnce(&g_monitor_once,start_audio_monitor,NULL,NULL);
    return TRUE;
}
static void ensure_voice_start(void)
{
    if(g_hooks_installed && !g_config_host)
        InitOnceExecuteOnce(&voice_once,voice_start,NULL,NULL);
}

/* Each argument occupies one 32-bit stack slot in the x86 DirectSound ABI. */
HRESULT WINAPI sound1(DWORD a0, DWORD a1, DWORD a2)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2);
    Fn fn=(Fn)(void *)system_export("DirectSoundCreate");
    ensure_voice_start();
    return fn?fn(a0,a1,a2):E_FAIL;
}
HRESULT WINAPI sound2(DWORD a0, DWORD a1)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1);
    Fn fn=(Fn)(void *)system_export("DirectSoundEnumerateA");
    ensure_voice_start();
    return fn?fn(a0,a1):E_FAIL;
}
HRESULT WINAPI sound3(DWORD a0, DWORD a1)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1);
    Fn fn=(Fn)(void *)system_export("DirectSoundEnumerateW");
    ensure_voice_start();
    return fn?fn(a0,a1):E_FAIL;
}
HRESULT WINAPI sound4(void)
{
    typedef HRESULT (WINAPI *Fn)(void);
    Fn fn=(Fn)(void *)system_export("DllCanUnloadNow");
    return fn?fn():E_FAIL;
}
HRESULT WINAPI sound5(DWORD a0, DWORD a1, DWORD a2)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2);
    Fn fn=(Fn)(void *)system_export("DllGetClassObject");
    return fn?fn(a0,a1,a2):E_FAIL;
}
HRESULT WINAPI sound6(DWORD a0, DWORD a1, DWORD a2)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2);
    Fn fn=(Fn)(void *)system_export("DirectSoundCaptureCreate");
    return fn?fn(a0,a1,a2):E_FAIL;
}
HRESULT WINAPI sound7(DWORD a0, DWORD a1)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1);
    Fn fn=(Fn)(void *)system_export("DirectSoundCaptureEnumerateA");
    return fn?fn(a0,a1):E_FAIL;
}
HRESULT WINAPI sound8(DWORD a0, DWORD a1)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1);
    Fn fn=(Fn)(void *)system_export("DirectSoundCaptureEnumerateW");
    return fn?fn(a0,a1):E_FAIL;
}
HRESULT WINAPI sound9(DWORD a0, DWORD a1)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1);
    Fn fn=(Fn)(void *)system_export("GetDeviceID");
    return fn?fn(a0,a1):E_FAIL;
}
HRESULT WINAPI sound10(DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6, DWORD a7, DWORD a8, DWORD a9)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6, DWORD a7, DWORD a8, DWORD a9);
    Fn fn=(Fn)(void *)system_export("DirectSoundFullDuplexCreate");
    return fn?fn(a0,a1,a2,a3,a4,a5,a6,a7,a8,a9):E_FAIL;
}
HRESULT WINAPI sound11(DWORD a0, DWORD a1, DWORD a2)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2);
    Fn fn=(Fn)(void *)system_export("DirectSoundCreate8");
    ensure_voice_start();
    return fn?fn(a0,a1,a2):E_FAIL;
}
HRESULT WINAPI sound12(DWORD a0, DWORD a1, DWORD a2)
{
    typedef HRESULT (WINAPI *Fn)(DWORD a0, DWORD a1, DWORD a2);
    Fn fn=(Fn)(void *)system_export("DirectSoundCaptureCreate8");
    return fn?fn(a0,a1,a2):E_FAIL;
}
