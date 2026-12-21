/* Only the index ships. The user generates the script from their US disc.
 * Keep raw page bytes in slot order so both sources use identical formatting. */
#include <zlib.h>
typedef struct { DWORD start, packed, unpacked; } KonamiBlock;
typedef struct { unsigned short block, length; DWORD offset, checksum; } KonamiPage;
typedef struct { unsigned short voice, slot; DWORD hash, offset; } KonamiRoute;
#include "konami_index.h"

#define KONAMI_KEY "Use Konami English script"
static int konami_enabled;
static char konami_text[KONAMI_SLOTS][160];
static BYTE konami_loaded[sizeof konami_blocks / sizeof *konami_blocks];

static int konami_setting(const char *ini)
{
    char value[24];
    GetPrivateProfileStringA("voice",KONAMI_KEY,"false",value,sizeof value,ini);
    return !lstrcmpiA(value,"true") || !lstrcmpiA(value,"yes") || !strcmp(value,"1");
}

static HANDLE konami_open(void)
{
    char path[MAX_PATH];
    HANDLE file;
    LARGE_INTEGER size;
    if(strlen(g_dir)+sizeof "Data.ysd">sizeof path) return INVALID_HANDLE_VALUE;
    lstrcpyA(path,g_dir);
    lstrcatA(path,"Data.ysd");
    file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(file!=INVALID_HANDLE_VALUE && (!GetFileSizeEx(file,&size) || size.QuadPart!=KONAMI_SIZE)) {
        CloseHandle(file);
        return INVALID_HANDLE_VALUE;
    }
    return file;
}

/* Both games use these same dialogue colours and literal \n breaks.
 * Keep the original colour commands, but omit PS2 scale commands. */
static void konami_copy(char *dest,const BYTE *data,const KonamiPage *page)
{
    unsigned i,n=0;
    int coloured=0,previous_space=0;
    if(page->length>=sizeof konami_text[0] || crc32(0,data,page->length)!=page->checksum) return;
    for(i=0;i<page->length;i++) {
        BYTE c=data[i];
        if(c==0x81 && i+1<page->length && data[i+1]==0xf4) { i++; continue; }
        if(c=='\t') c=' ';
        if(c=='<') {
            const BYTE *end=memchr(data+i,'>',page->length-i);
            if(!end) { dest[0]=0; return; }
            unsigned len=(unsigned)(end-(data+i))+1;
            if((len==8 && !memcmp(data+i,"<color:>",8)) ||
               (len==18 && (!memcmp(data+i,"<color:0xffBBFDC2>",18) ||
                            !memcmp(data+i,"<color:0xffacdae8>",18)))) {
                memcpy(dest+n,data+i,len);
                n+=len;
                coloured=1;
            }
            i+=len-1;
        } else {
            /* Tags occupy no display width. Remember the last visible
             * character across them, including opening and reset tags. */
            if(c==' ' && previous_space) continue;
            previous_space=(c==' ');
            dest[n++]=(char)c;
        }
    }
    dest[n]=0;
    /* All indexed colour pages already fit the PC text box. Preserve
     * their wrapping so invisible command bytes never count as letters. */
    if(coloured) return;
    /* Only the generator-approved long rows need a new break. All other
     * pages keep Konami's wrapping, including pauses between short lines. */
    for(i=0;i<n;) {
        char *end=strstr(dest+i,"\\n");
        unsigned limit=end?(unsigned)(end-dest):n;
        if(limit-i>42 && n+1<160) {
            unsigned cut=i+38;
            while(cut>i && dest[cut]!=' ') cut--;
            if(cut>i) {
                memmove(dest+cut+2,dest+cut+1,n-cut);
                dest[cut]='\\'; dest[cut+1]='n';
            }
            break;
        }
        i=limit+2;
    }
}

/* Scene packs also contain large graphics and model assets. Stream past
 * the prefix, keep only the dialogue span and stop at its last byte.
 * konami_copy checks each page CRC before exposing it to the game. */
#define SCRIPT_FILE "script\\konami.bin"
#define SCRIPT_MAGIC "YS6TXT01"
static DWORD script_layout(DWORD *offsets)
{
    DWORD size=8;
    for(unsigned i=1;i<KONAMI_SLOTS;i++) {
        if(offsets) offsets[i]=size;
        size+=konami_pages[i].length;
    }
    return size;
}

/* Validate all pages before activating any text. A stale or broken cache
 * falls back to the original archive, then to the PC localization. */
static int script_load(void)
{
    char path[MAX_PATH];
    DWORD size=script_layout(NULL),pos=8;
    int ok=0;
    if(strlen(g_dir)+sizeof SCRIPT_FILE>sizeof path) return 0;
    wsprintfA(path,"%s%s",g_dir,SCRIPT_FILE);
    HANDLE f=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER actual;
    BYTE *data=HeapAlloc(GetProcessHeap(),0,size);
    if(!data || !GetFileSizeEx(f,&actual) || actual.QuadPart!=size ||
       !read_at(f,0,data,size) || memcmp(data,SCRIPT_MAGIC,8)) goto done;
    for(unsigned i=1;i<KONAMI_SLOTS;i++) {
        const KonamiPage *p=&konami_pages[i];
        if(!p->length) continue;
        if(crc32(0,data+pos,p->length)!=p->checksum) goto done;
        pos+=p->length;
    }
    pos=8;
    for(unsigned i=1;i<KONAMI_SLOTS;i++) {
        const KonamiPage *p=&konami_pages[i];
        if(p->length) konami_copy(konami_text[i],data+pos,p);
        pos+=p->length;
    }
    memset(konami_loaded,1,sizeof konami_loaded);
    ok=1;
done:
    if(data) HeapFree(GetProcessHeap(),0,data);
    CloseHandle(f);
    return ok;
}

static int konami_extract_at(HANDLE file,ULONGLONG base,unsigned block,BYTE *pack,const DWORD *offsets)
{
    const KonamiBlock *b=&konami_blocks[block];
    enum { CHUNK=65536 };
    DWORD first=b->unpacked,end=0,remaining=b->packed,got;
    z_stream z={0};
    BYTE *buf,*text;
    unsigned i;
    int ok=0;
    for(i=1;i<KONAMI_SLOTS;i++) {
        const KonamiPage *p=&konami_pages[i];
        if(!p->length || p->block!=block) continue;
        if(p->offset<first) first=p->offset;
        if(p->offset+p->length>end) end=p->offset+p->length;
    }
    LARGE_INTEGER at;
    at.QuadPart=base+b->start;
    if(end<=first || end>b->unpacked || b->start>KONAMI_SIZE || b->packed>KONAMI_SIZE-b->start ||
       !SetFilePointerEx(file,at,NULL,FILE_BEGIN)) return 0;
    buf=HeapAlloc(GetProcessHeap(),0,2*CHUNK+(end-first));
    if(!buf) return 0;
    text=buf+2*CHUNK;
    if(inflateInit(&z)!=Z_OK) goto done;
    while(z.total_out<end) {
        DWORD start=z.total_out;
        int status;
        if(!z.avail_in) {
            DWORD n=remaining<CHUNK?remaining:CHUNK;
            if(!n || !ReadFile(file,buf,n,&got,NULL) || got!=n) break;
            remaining-=n;
            z.next_in=buf; z.avail_in=n;
        }
        z.next_out=buf+CHUNK;
        z.avail_out=end-start<CHUNK?end-start:CHUNK;
        status=inflate(&z,Z_NO_FLUSH);
        if(status!=Z_OK && status!=Z_STREAM_END) break;
        if(z.total_out>first) {
            DWORD from=start>first?start:first;
            memcpy(text+(from-first),buf+CHUNK+(from-start),z.total_out-from);
        }
        if(status==Z_STREAM_END) break;
    }
    ok=z.total_out==end;
    inflateEnd(&z);
    if(ok) for(i=1;i<KONAMI_SLOTS;i++) {
        const KonamiPage *p=&konami_pages[i];
        if(!p->length || p->block!=block) continue;
        const BYTE *raw=text+(p->offset-first);
        if(pack) {
            if(crc32(0,raw,p->length)!=p->checksum) { ok=0; break; }
            memcpy(pack+offsets[i],raw,p->length);
        } else konami_copy(konami_text[i],raw,p);
    }
done:
    HeapFree(GetProcessHeap(),0,buf);
    return ok;
}

static void konami_load(unsigned block)
{
    static int checked;
    if(!checked) {
        checked=1;
        if(script_load()) return;
    }
    HANDLE file=konami_open();
    konami_loaded[block]=1;
    if(file==INVALID_HANDLE_VALUE) {
        plog("# Konami script unavailable: check ps2/script/konami.bin or US Data.ysd\r\n");
        konami_enabled=0;
        return;
    }
    if(!konami_extract_at(file,0,block,NULL,NULL)) plog("# Could not unpack Konami dialogue block %u\r\n",block);
    CloseHandle(file);
}

static const char *konami_dialogue(const char *wav,int language,const char *original,DWORD hash,DWORD offset)
{
    int id;
    unsigned i;
    if(!konami_enabled || language!=1 || !wav) return original;
    id=voice_lookup(wav,1,1)+1;
    /* These two mapped pages have text on disc but no English recording. */
    if(!id && !_stricmp(wav,"V_Maple_500.wav")) id=4173;
    if(!id && !_stricmp(wav,"V_Leav_040.wav")) id=4174;
    if(id<=0 || id>4174 || !konami_pages[id].length) return original;
    for(i=0;i<sizeof konami_routes/sizeof *konami_routes;i++) {
        const KonamiRoute *r=&konami_routes[i];
        if(r->voice==id && r->hash==hash && (!r->offset || r->offset==offset)) {
            id=r->slot;
            break;
        }
    }
    if(!konami_loaded[konami_pages[id].block]) konami_load(konami_pages[id].block);
    return konami_text[id][0]?konami_text[id]:original;
}
