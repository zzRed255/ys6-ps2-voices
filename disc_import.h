/* One-time import from the US PS2 DVD. Only read fixed ISO9660 paths.
 * No mounts, external processes or disc-supplied output paths. Runs at
 * first audio initialization, outside DllMain, before audio startup. */
typedef struct { ULONGLONG pos; DWORD size; } DiscExtent;
typedef struct { HANDLE file; ULONGLONG size; DiscExtent voices[2],script; } DiscImage;
typedef char DiscName[32];
static const unsigned disc_counts[2]={4216,4172};
static const char *const disc_lang[2]={"jp","en"};
#define CAPTION_COUNT 23
static HWND disc_status,disc_meter;
enum { DISC_IMPORT, DISC_VERIFY, DISC_REPAIR };
static int disc_mode,disc_missing,disc_changed,disc_fixed;
static const char *disc_error;
static int disc_seen_iso;
static const char *disc_actions[]={"Importing","Verifying","Repairing"};

/* Retain only validated offsets, names and the small script while the
 * launcher asks about repair. The open ISO denies writes and replacement. */
typedef struct {
    ArchiveClip clips[4216];
    DiscName names[4216];
    BYTE dirty[4217]; /* last slot after the language's clips is voices.idx */
    int changed;
} DiscPack;
typedef struct {
    DiscImage image;
    DiscPack packs[2];
    char game[MAX_PATH],dest[MAX_PATH];
    BYTE *script;
    DWORD script_size,pictures;
} DiscPlan;
static DiscPlan *pending;
static BYTE *compare_buf;
#define COMPARE_SIZE (256u*1024)

static void disc_release(void)
{
    if(!pending) return;
    CloseHandle(pending->image.file);
    if(pending->script) HeapFree(GetProcessHeap(),0,pending->script);
    HeapFree(GetProcessHeap(),0,pending);
    pending=NULL;
}

static DWORD disc_tick,disc_paint;
static void disc_yield(void)
{
    if(GetTickCount()-disc_tick>=64) {
        Sleep(3);
        disc_tick=GetTickCount();
    }
}

static void disc_progress(const char *phase,DWORD done,DWORD total)
{
    char message[160];
    MSG msg;
    disc_yield();
    if(!disc_status || (done!=total && GetTickCount()-disc_paint<100)) return;
    disc_paint=GetTickCount();
    wsprintfA(message,"Ys VI  -  %s PS2 files\r\n%s   %lu%%   (%lu / %lu %s)",
        disc_actions[disc_mode],phase,(DWORD)(100ULL*done/total),
        total>1000000?done>>20:done,total>1000000?total>>20:total,total>1000000?"MiB":total==CAPTION_COUNT?"pictures":total<1000?"scenes":"clips");
    SetWindowTextA(disc_status,message);
    if(disc_meter) {
        MoveWindow(disc_meter,16,49,(int)(444ULL*done/total),8,TRUE);
        InvalidateRect(disc_status,NULL,TRUE);
    }
    UpdateWindow(disc_status);
    while(PeekMessageA(&msg,disc_status,0,0,PM_REMOVE)) {
        if(msg.message==WM_QUIT) { PostQuitMessage((int)msg.wParam); break; }
        DispatchMessageA(&msg);
    }
}

static int disc_read(DiscImage *disc,ULONGLONG pos,void *buf,DWORD size)
{
    LARGE_INTEGER offset;
    DWORD got;
    offset.QuadPart=pos;
    return pos<=disc->size && size<=disc->size-pos &&
        SetFilePointerEx(disc->file,offset,NULL,FILE_BEGIN) &&
        ReadFile(disc->file,buf,size,&got,NULL) && got==size;
}

static int disc_record(DiscImage *disc,const BYTE *r,DiscExtent *out)
{
    DWORD lba;
    memcpy(&lba,r+2,4);
    memcpy(&out->size,r+10,4);
    out->pos=(ULONGLONG)lba*2048;
    return !r[1] && !(r[25]&0x80) && out->size && out->pos<=disc->size &&
           out->size<=disc->size-out->pos;
}

static int disc_find(DiscImage *disc,DiscExtent dir,const char *name,int folder,DiscExtent *out)
{
    BYTE block[2048];
    DWORD off;
    if(dir.size>1024*1024) return 0;
    for(off=0;off<dir.size;off+=2048) {
        DWORD i=0,n=dir.size-off<2048?dir.size-off:2048;
        if(!disc_read(disc,dir.pos+off,block,n)) return 0;
        while(i<n && block[i]) {
            BYTE *r=block+i;
            unsigned len;
            if(r[0]<34 || r[0]>n-i || r[32]>r[0]-33) return 0;
            for(len=0;len<r[32] && r[33+len]!=';';len++) {}
            if(len==strlen(name) && !_strnicmp((char *)r+33,name,len) &&
               !!(r[25]&2)==folder) return disc_record(disc,r,out);
            i+=r[0];
        }
    }
    return 0;
}

static int disc_identify(DiscImage *disc)
{
    LARGE_INTEGER size;
    BYTE pvd[2048];
    DiscExtent root,dir,sub,serial;
    if(!GetFileSizeEx(disc->file,&size) || size.QuadPart<=0) return 0;
    disc->size=size.QuadPart;
    if(!disc_read(disc,32768,pvd,sizeof pvd) || memcmp(pvd,"\1CD001\1",7) ||
       pvd[128]!=0 || pvd[129]!=8 || pvd[156]<34 ||
       !disc_record(disc,pvd+156,&root) ||
       !disc_find(disc,root,"SLUS_209.80",0,&serial)) return 0;
    for(int en=0;en<2;en++) {
        if(!disc_find(disc,root,en?"ENDATA":"JPDATA",1,&dir) ||
           !disc_find(disc,dir,"SOUND",1,&sub) ||
           !disc_find(disc,sub,"VOICE.BIN",0,&disc->voices[en]) ||
           disc->voices[en].size!=(en?ENGLISH_ARCHIVE_SIZE:259817472u)) return 0;
    }
    return disc_find(disc,dir,"SCENE",1,&sub) &&
        disc_find(disc,sub,"DATA.YSD",0,&disc->script) && disc->script.size==KONAMI_SIZE;
}

static int disc_open(DiscImage *disc)
{
    WIN32_FIND_DATAA fd;
    HANDLE search;
    char path[MAX_PATH];
    int ok=0;
    disc_seen_iso=0;
    if(strlen(g_game_dir)+6>=MAX_PATH) return 0;
    wsprintfA(path,"%s*.iso",g_game_dir);
    search=FindFirstFileA(path,&fd);
    if(search==INVALID_HANDLE_VALUE) return 0;
    do {
        if((fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
           strlen(g_game_dir)+strlen(fd.cFileName)>=MAX_PATH) continue;
        wsprintfA(path,"%s%s",g_game_dir,fd.cFileName);
        disc_seen_iso=1;
        disc->file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(disc->file==INVALID_HANDLE_VALUE) continue;
        if(disc_identify(disc)) { ok=1; break; }
        CloseHandle(disc->file);
    } while(FindNextFileA(search,&fd));
    FindClose(search);
    return ok;
}

static int disc_folder(const char *path)
{
    DWORD attr;
    if(CreateDirectoryA(path,NULL)) return 1;
    attr=GetFileAttributesA(path);
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
}

static int disc_exists(const char *path)
{
    DWORD attr=GetFileAttributesA(path);
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}

/* Write alongside the destination, then publish without replacement. A
 * stopped import can be run again without clobbering finished/custom files. */
static HANDLE disc_temp(const char *path,char *tmp)
{
    wsprintfA(tmp,"%s.%08lX.tmp",path,GetCurrentProcessId());
    return CreateFileA(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
}

static int disc_finish(HANDLE file,const char *tmp,const char *path,int ok)
{
    if(!CloseHandle(file)) ok=0;
    /* Never discard a custom replacement. Only explicit Repair may replace
     * a differing file, and only after a unique backup succeeds. */
    if(ok && disc_mode==DISC_REPAIR) {
        if(disc_exists(path)) {
            char backup[MAX_PATH];
            int i;
            for(i=1;i<=999;i++) {
                wsprintfA(backup,"%s.%03d.bak",path,i);
                if(CopyFileA(path,backup,TRUE)) break;
                if(GetLastError()!=ERROR_FILE_EXISTS) { ok=0; break; }
            }
            if(i>999) ok=0;
            if(ok) ok=MoveFileExA(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        } else ok=MoveFileA(tmp,path);
        if(ok) { disc_fixed++; return 1; }
    } else if(ok && MoveFileA(tmp,path)) return 1;
    DeleteFileA(tmp);
    return ok && disc_exists(path);
}

static int disc_write(HANDLE file,const void *bytes,DWORD n)
{
    DWORD written;
    return WriteFile(file,bytes,n,&written,NULL) && written==n;
}

/* Compare in chunks. Never treat a locked file as a confirmed difference. */
static int disc_compare(const char *path,const void *data,DWORD size)
{
    BYTE *block=compare_buf;
    DWORD got,offset=0;
    BY_HANDLE_FILE_INFORMATION info;
    int same=1;
    HANDLE file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(file==INVALID_HANDLE_VALUE) {
        DWORD err=GetLastError();
        if(err!=ERROR_FILE_NOT_FOUND && err!=ERROR_PATH_NOT_FOUND) return -1;
        disc_missing++;
        return 0;
    }
    if(!GetFileInformationByHandle(file,&info) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) same=-1;
    else if(info.nFileSizeHigh || info.nFileSizeLow!=size) same=0;
    while(same==1 && offset<size) {
        DWORD n=min(size-offset,COMPARE_SIZE);
        if(!ReadFile(file,block,n,&got,NULL) || got!=n) same=-1;
        else if(memcmp(block,(const BYTE *)data+offset,n)) same=0;
        offset+=n;
    }
    CloseHandle(file);
    if(!same) disc_changed++;
    return same;
}

static int disc_save(const char *path,const void *data,DWORD size)
{
    char tmp[MAX_PATH];
    HANDLE file;
    if(disc_mode!=DISC_IMPORT) {
        int same=disc_compare(path,data,size);
        if(same<0) return 0;
        if(same || disc_mode==DISC_VERIFY) return 1;
    } /* Import checked clip existence before decoding. MoveFileA still
       * refuses to overwrite a file created while we were working. */
    file=disc_temp(path,tmp);
    if(file==INVALID_HANDLE_VALUE) return 0;
    return disc_finish(file,tmp,path,disc_write(file,data,size));
}

/* Check the actual disc data before publishing. Both final clip headers
 * extend beyond their file. Never read sectors belonging to VoiceInf.ini. */
static int disc_stream(DiscImage *disc,int en,DWORD checksum,DiscPack *pack,const char *label)
{
    BYTE *buf=HeapAlloc(GetProcessHeap(),0,1<<20);
    DiscExtent part=disc->voices[en];
    DWORD i=0,crc=0,pos=0;
    unsigned count=disc_counts[en],index=0;
    if(!buf) return 0;
    while(i<part.size) {
        DWORD n=part.size-i;
        if(n>(1<<20)) n=1<<20;
        if(!disc_read(disc,part.pos+i,buf,n)) break;
        /* Both chunks and VAG headers start on sector boundaries. */
        while(index<count && pos<i+n) {
            if(pos<i || i+n-pos<48) goto invalid;
            const BYTE *h=buf+(pos-i);
            ArchiveClip *clip=&pack->clips[index++];
            DWORD bytes=be32(h+12);
            clip->offset=pos+48;
            clip->rate=be32(h+16);
            if(!bytes || bytes%16 || bytes>MAX_AUDIO_BYTES || !clip->rate || clip->rate>192000 ||
               (bytes>part.size-clip->offset && index!=count)) goto invalid;
            clip->size=min(bytes,part.size-clip->offset)&~15u;
            if(!memcmp(h,"VAGp",4)) memcpy(clip->name,h+32,16);
            pos=(clip->offset+bytes+2047)&~2047u;
        }
        crc=crc32(crc,buf,n);
        disc_yield();
        i+=n;
        if(!(i&0xffffff) || i==part.size) disc_progress(label,i,part.size);
    }
invalid:
    HeapFree(GetProcessHeap(),0,buf);
    return i==part.size && crc==checksum && index==count && pos>=part.size;
}

static int disc_audio_name(const char *name)
{
    unsigned n=0;
    while((name[n]>='a' && name[n]<='z') || (name[n]>='A' && name[n]<='Z') ||
          (name[n]>='0' && name[n]<='9') || name[n]=='_') n++;
    return n && (!_stricmp(name+n,".wa") || !_stricmp(name+n,".wav"));
}

static int disc_wav(DiscImage *disc,DiscExtent part,const ArchiveClip *clip,const char *path)
{
    BYTE *raw,*pcm;
    DWORD bytes;
    WAVEFORMATEX fmt;
    DWORD wav[11]={0x46464952,0,0x45564157,0x20746d66,16,0,0,0,0,0x61746164,0};
    int ok;
    if(disc_mode==DISC_IMPORT && disc_exists(path)) return 1;
    raw=HeapAlloc(GetProcessHeap(),0,clip->size);
    if(!raw) return 0;
    ok=disc_read(disc,part.pos+clip->offset,raw,clip->size) &&
        decode_prefixed(sizeof wav,raw,clip->size,clip->rate,&fmt,&pcm,&bytes);
    HeapFree(GetProcessHeap(),0,raw);
    if(!ok) return 0;
    wav[1]=36+bytes;
    memcpy(wav+5,&fmt,16);
    wav[10]=bytes;
    memcpy(pcm,wav,sizeof wav);
    ok=disc_save(path,pcm,bytes+sizeof wav);
    HeapFree(GetProcessHeap(),0,pcm);
    return ok;
}

static void disc_names(DiscPack *pack,int en)
{
    unsigned short seen[8192]={0};
    /* Work backwards so the last copy keeps its name. Probe on collisions. */
    for(unsigned i=disc_counts[en];i--;) {
        const char *name=pack->clips[i].name;
        if(disc_audio_name(name)) {
            unsigned h=name_bucket(name);
            while(seen[h] && _stricmp(name,pack->clips[seen[h]-1].name)) h=(h+1)&8191;
            if(!seen[h]) {
                seen[h]=(unsigned short)(i+1);
                lstrcpyA(pack->names[i],name);
                continue;
            }
        }
        wsprintfA(pack->names[i],en?"en_ps2_%05u.wav":"ps2_%05u.wav",i+1);
    }
}

static int disc_voices(DiscPlan *plan,int en,const char *folder)
{
    DiscPack *pack=&plan->packs[en];
    unsigned count=disc_counts[en];
    char path[MAX_PATH];
    if(disc_mode!=DISC_REPAIR) disc_names(pack,en);
    for(unsigned i=0;i<=count;i++) {
        if(disc_mode==DISC_REPAIR && !pack->dirty[i]) continue;
        int before=disc_missing+disc_changed;
        if(i==count) {
            wsprintfA(path,"%s\\voices.idx",folder);
            if(disc_mode==DISC_IMPORT && disc_exists(path)) return 1;
            if(!disc_save(path,pack->names,count*sizeof(DiscName))) return 0;
        } else {
            wsprintfA(path,"%s\\%s",folder,pack->names[i]);
            if(!disc_wav(&plan->image,plan->image.voices[en],pack->clips+i,path)) return 0;
            disc_yield();
            if(!(i%32) || i+1==count) disc_progress(en?"English voices":"Japanese voices",i+1,count);
        }
        if(disc_mode==DISC_VERIFY && before!=disc_missing+disc_changed)
            pack->dirty[i]=pack->changed=1;
    }
    return 1;
}

/* Build directly from a disc extent or legacy Data.ysd. The launcher
 * compares the same deterministic bytes without writing during Verify. */
static int script_save(HANDLE file,ULONGLONG base,const char *path)
{
    DWORD offsets[KONAMI_SLOTS];
    DWORD size=script_layout(offsets);
    char folder[MAX_PATH];
    unsigned count=sizeof konami_blocks/sizeof *konami_blocks;
    BYTE *pack=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,size);
    if(!pack) return 0;
    int ok=0;
    memcpy(pack,SCRIPT_MAGIC,8);
    for(unsigned i=0;i<count;i++) {
        if(!konami_extract_at(file,base,i,pack,offsets)) goto done;
        disc_progress("Konami dialogue",i+1,count);
    }
    wsprintfA(folder,"%sscript",g_dir);
    if(disc_mode!=DISC_VERIFY && !disc_folder(folder)) goto done;
    int before=disc_missing+disc_changed;
    ok=disc_save(path,pack,size);
    if(ok && disc_mode==DISC_VERIFY && before!=disc_missing+disc_changed) {
        pending->script=pack;
        pending->script_size=size;
        return 1;
    }
done:
    HeapFree(GetProcessHeap(),0,pack);
    return ok;
}

#include "caption_import.h"

static int disc_run(int mode,int show)
{
    DiscImage disc;
    char script[MAX_PATH],folder[MAX_PATH],path[MAX_PATH];
    int need[2],copy,ok=0;
    if(mode!=DISC_REPAIR) disc_release();
    disc_mode=mode;
    disc_tick=GetTickCount();
    disc_paint=disc_tick-100;
    disc_missing=disc_changed=disc_fixed=0;
    disc_error="The installation path is too long. Move the game to a shorter path.";
    if(strlen(g_dir)+64>=MAX_PATH) { disc_release(); return -1; }
    wsprintfA(script,"%s%s",g_dir,SCRIPT_FILE);
    copy=mode || !disc_exists(script);
    if(copy && mode==DISC_IMPORT) {
        HANDLE legacy=konami_open();
        if(legacy!=INVALID_HANDLE_VALUE) {
            copy=!script_save(legacy,0,script);
            CloseHandle(legacy);
            plog("# Konami script conversion %s\r\n",copy?"unavailable, keeping archive fallback":"complete");
        }
    }
    for(int en=0;en<2;en++) {
        wsprintfA(path,"%svoice\\%s\\voices.idx",g_dir,disc_lang[en]);
        need[en]=mode || !disc_exists(path);
    }
    DWORD pictures=mode?ALL_CAPTIONS:caption_missing();
    if(!need[0] && !need[1] && !copy && !pictures) { disc_error=NULL; return 1; }
    if(mode==DISC_REPAIR) {
        disc_error="Run Verify again before repairing files.";
        if(!pending || strcmp(g_game_dir,pending->game) || strcmp(g_dir,pending->dest)) {
            disc_release();
            return -1;
        }
        disc=pending->image;
        copy=pending->script!=NULL;
        pictures=pending->pictures;
        for(int en=0;en<2;en++) need[en]=pending->packs[en].changed;
    } else if(!disc_open(&disc)) {
        disc_error=disc_seen_iso?"No readable US Ys VI disc (SLUS_209.80) was found. Check the ISO region and file integrity.":
            "Place the US Ys VI PS2 .iso beside config_dx9.exe and retry.";
        return 0;
    }
    disc_error="Insufficient memory for the PS2 file check.";
    if(!pending) {
        pending=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof *pending);
        if(!pending) { CloseHandle(disc.file); return -1; }
        pending->image=disc;
        lstrcpyA(pending->game,g_game_dir);
        lstrcpyA(pending->dest,g_dir);
    }
    if(mode!=DISC_IMPORT) {
        compare_buf=HeapAlloc(GetProcessHeap(),0,COMPARE_SIZE);
        if(!compare_buf) { disc_release(); return -1; }
    }
    HANDLE thread=GetCurrentThread();
    int priority=GetThreadPriority(thread);
    int lowered=priority>=THREAD_PRIORITY_NORMAL && priority!=THREAD_PRIORITY_ERROR_RETURN &&
                SetThreadPriority(thread,THREAD_PRIORITY_BELOW_NORMAL);
    if(mode==DISC_IMPORT) plog("# US PS2 disc found, preparing local files\r\n");
    if(show) {
        disc_status=CreateWindowExA(WS_EX_TOPMOST,"STATIC","Preparing Ys VI voices...",
            WS_POPUP|WS_BORDER|WS_VISIBLE|SS_CENTER,
            (GetSystemMetrics(SM_CXSCREEN)-480)/2,(GetSystemMetrics(SM_CYSCREEN)-72)/2,
            480,72,NULL,NULL,GetModuleHandleA(NULL),NULL);
        if(disc_status) disc_meter=CreateWindowExA(0,"STATIC",NULL,WS_CHILD|WS_VISIBLE|SS_GRAYRECT,
            16,49,1,8,disc_status,NULL,GetModuleHandleA(NULL),NULL);
    }
    disc_error="Cannot prepare the ps2 folder. Check permissions and available space.";
    wsprintfA(folder,"%svoice",g_dir);
    if(mode!=DISC_VERIFY && (!disc_folder(g_dir) || !disc_folder(folder))) goto done;
    disc_error="The Japanese voice archive failed its checksum or could not be read. Check your ISO.";
    if(mode!=DISC_REPAIR && need[0] && !disc_stream(&disc,0,0xfdec0f0eu,&pending->packs[0],"Checking Japanese archive")) goto done;
    disc_error="The English voice archive failed its checksum or could not be read. Check your ISO.";
    if(mode!=DISC_REPAIR && need[1] && !disc_stream(&disc,1,0xada0fee1u,&pending->packs[1],"Checking English archive")) goto done;
    if(copy) {
        disc_error="Cannot process ps2\\script\\konami.bin. Check the US disc image and folder permissions.";
        if(mode==DISC_REPAIR) {
            wsprintfA(folder,"%sscript",g_dir);
            if(!disc_folder(folder) || !disc_save(script,pending->script,pending->script_size)) goto done;
        } else if(!script_save(disc.file,disc.script.pos,script)) goto done;
    }
    if(pictures) {
        disc_error="Cannot import English tabulae and captions. Check the US ISO and ps2/assets permissions.";
        if(!caption_import(pending,pictures)) goto done;
    }
    for(int en=0;en<2;en++) if(need[en]) {
        disc_error=en?"English files could not be processed. Close the game and check permissions and space in ps2\\voice\\en.":
            "Japanese files could not be processed. Close the game and check permissions and space in ps2\\voice\\jp.";
        wsprintfA(folder,"%svoice\\%s",g_dir,disc_lang[en]);
        if((mode!=DISC_VERIFY && !disc_folder(folder)) || !disc_voices(pending,en,folder)) goto done;
    }
    ok=1;
done:
    if(lowered) SetThreadPriority(thread,priority);
    if(compare_buf) { HeapFree(GetProcessHeap(),0,compare_buf); compare_buf=NULL; }
    if(!ok || mode!=DISC_VERIFY || !(disc_missing+disc_changed)) disc_release();
    if(disc_status) { DestroyWindow(disc_status); disc_status=disc_meter=NULL; }
    if(ok) disc_error=NULL;
    if(mode==DISC_IMPORT) plog("# PS2 disc import %s\r\n",ok?"complete":"incomplete");
    return ok?1:-1;
}

static int disc_import(int show)
{
    int result=disc_run(DISC_IMPORT,show);
    if(result<1) {
        plog("# Disc import: %s\r\n",disc_error);
        if(show && result<0) MessageBoxA(NULL,disc_error,"Ys VI - Import incomplete. Restart to retry.",MB_OK|MB_ICONWARNING);
    }
    return result;
}

static int voice_language(const char *ini)
{
    char lang[24];
    GetPrivateProfileStringA("voice","Voice language","jp",lang,sizeof lang,ini);
    return !lstrcmpiA(lang,"en") || !lstrcmpiA(lang,"english");
}

static void disc_select(void)
{
    char path[MAX_PATH];
    DWORD size;
    HANDLE file;
    int en;
    imported_count=0;
    if(strlen(g_dir)+64>=MAX_PATH) return;
    wsprintfA(path,"%sys6voice.ini",g_dir);
    preferred_english=en=voice_language(path);
    wsprintfA(path,"%svoice\\%s\\voices.idx",g_dir,disc_lang[en]);
    file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(file==INVALID_HANDLE_VALUE) return;
    size=disc_counts[en]*sizeof imported_names[0];
    if(GetFileSize(file,NULL)==size && read_at(file,0,imported_names,size)) {
        imported_count=disc_counts[en];
        for(unsigned i=0;i<imported_count;i++) {
            if(!memchr(imported_names[i],0,sizeof imported_names[i]) ||
               !disc_audio_name(imported_names[i])) { imported_count=0; break; }
        }
        imported_english=en;
    }
    CloseHandle(file);
    plog("# Imported %s voice index: %u entries\r\n",disc_lang[en],imported_count);
}
