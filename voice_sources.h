/* Included after pcm_chunks in ys6hook.c. Lazy archive indexing, bounded reads,
 * and PS2 mono ADPCM decoding. No VoiceInf.ini or extracted files required. */
#define MAX_ARCHIVE_CLIPS 8192
#define MAX_AUDIO_BYTES (64u * 1024 * 1024)
#include "english_voices.h"
typedef struct { DWORD offset, size, rate; char name[17]; } ArchiveClip;
static HANDLE g_archive = INVALID_HANDLE_VALUE;
static ArchiveClip *g_archive_clips;
static DWORD g_archive_count;
static int g_archive_checked;
static int g_archive_english;
static int preferred_english;
/* Hash exactly the 16 header bytes used by the legacy lookup. Insert in
 * ascending ID order so a repeated header still selects its last entry. */
static unsigned short alias_heads[8192],alias_next[4216];
static unsigned short clip_heads[8192],clip_next[MAX_ARCHIVE_CLIPS];
static INIT_ONCE alias_once=INIT_ONCE_STATIC_INIT;
static unsigned name_bucket(const char *s)
{
    unsigned h=0;
    for(unsigned i=0;i<16 && s[i];i++) h=h*33+((unsigned char)s[i]|32);
    return h&8191;
}
static BOOL CALLBACK index_aliases(PINIT_ONCE once,PVOID arg,PVOID *context)
{
    (void)once; (void)arg; (void)context;
    for(unsigned i=0;i<4216;i++) {
        unsigned h=name_bucket(english_aliases[i].name);
        alias_next[i]=alias_heads[h]; alias_heads[h]=(unsigned short)(i+1);
    }
    return TRUE;
}

static DWORD be32(const uint8_t *p)
{
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | p[3];
}

static int read_at(HANDLE file, DWORD offset, void *buffer, DWORD size)
{
    /* The caller holds the audio lock: archive reads share one file cursor. */
    DWORD got;
    return SetFilePointer(file, offset, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER
        && ReadFile(file, buffer, size, &got, NULL) && got == size;
}

static int voice_path(char *path, const char *name)
{
    if (!name[0] || strpbrk(name, "\\/:") || strstr(name, "..")) return 0;
    if (lstrlenA(g_dir) + 6 + lstrlenA(name) >= MAX_PATH) return 0;
    lstrcpyA(path, g_dir); lstrcatA(path, "voice\\"); lstrcatA(path, name);
    return 1;
}

static void close_archive(void)
{
    if (g_archive != INVALID_HANDLE_VALUE) CloseHandle(g_archive);
    g_archive = INVALID_HANDLE_VALUE;
    if (g_archive_clips) HeapFree(GetProcessHeap(), 0, g_archive_clips);
    g_archive_clips = NULL; g_archive_count = 0; g_archive_checked = 0;
    g_archive_english=0;
}

static int open_archive(void)
{
    char path[MAX_PATH];
    DWORD size, high, pos = 0, fingerprint=2166136261u;
    uint8_t header[48];
    HANDLE mapping=NULL;
    const BYTE *view=NULL;
    DWORD base=0, span=0;
    if (g_archive_checked) return g_archive != INVALID_HANDLE_VALUE;
    g_archive_checked = 1;
    if(!voice_path(path,preferred_english?"Voice_en.bin":"Voice_jp.bin")) return 0;
    if(GetFileAttributesA(path)==INVALID_FILE_ATTRIBUTES && !voice_path(path,"Voice.bin")) return 0;
    g_archive = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_archive == INVALID_HANDLE_VALUE) return 0;
    size = GetFileSize(g_archive, &high);
    if (high || size < 48 || size > 0x7ffff000u) goto invalid;
    g_archive_clips = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ArchiveClip) * MAX_ARCHIVE_CLIPS);
    if (!g_archive_clips) goto invalid;
    /* Scan only header pages. Keep the 32-bit address-space reservation
     * bounded, then release the view before the first decode. */
    mapping=CreateFileMappingA(g_archive,NULL,PAGE_READONLY,0,0,NULL);
    ZeroMemory(clip_heads,sizeof clip_heads);
    while (pos <= size - 48) {
        DWORD bytes, rate, next;
        ArchiveClip *clip;
        if (g_archive_count == MAX_ARCHIVE_CLIPS) goto invalid;
        if(mapping && (!view || pos-base+48>span)) {
            if(view) UnmapViewOfFile(view);
            base=pos & ~65535u;
            span=size-base;
            if(span>8u*1024*1024) span=8u*1024*1024;
            view=MapViewOfFile(mapping,FILE_MAP_READ,0,base,span);
            if(!view) { CloseHandle(mapping); mapping=NULL; }
        }
        if(view) memcpy(header,view+(pos-base),48);
        else if(!read_at(g_archive,pos,header,48)) goto invalid;
        fingerprint=fnv_bytes(fingerprint,header,48);
        /* Four entries in the supported archive have erased magic/name fields.
         * Keep their ordinal slots so ps2_<voice-id> names remain exact. */
        if (memcmp(header, "VAGp", 4) && memcmp(header, "\0\0\0\0", 4)) goto invalid;
        bytes = be32(header + 12); rate = be32(header + 16);
        if (!bytes || bytes % 16 || bytes > MAX_AUDIO_BYTES || !rate || rate > 192000) goto invalid;
        clip = &g_archive_clips[g_archive_count++];
        clip->offset = pos + 48; clip->rate = rate;
        clip->size = bytes;
        if (bytes > size - clip->offset) {
            /* The supplied disc's last entry has an overlong declared size.
             * Decode only complete frames physically present, like extraction. */
            clip->size = (size - clip->offset) & ~15u;
            plog("# archive final entry %d truncated; using available frames\r\n", g_archive_count);
        }
        if (!memcmp(header, "VAGp", 4)) CopyMemory(clip->name, header + 32, 16);
        unsigned h=name_bucket(clip->name);
        clip_next[g_archive_count-1]=clip_heads[h];
        clip_heads[h]=(unsigned short)g_archive_count;
        next = (pos + 48 + bytes + 2047) & ~2047u;
        if (next <= pos) goto invalid;
        pos = next;
    }
    if(view) UnmapViewOfFile(view);
    if(mapping) CloseHandle(mapping);
    /* Pin the alias table to the complete header/index layout of the US disc.
     * File size/count alone must not enable remapping on an unrelated archive. */
    g_archive_english=g_archive_count==4172 && size==ENGLISH_ARCHIVE_SIZE &&
        fingerprint==ENGLISH_ARCHIVE_FINGERPRINT;
    plog("# Voice.bin indexed: %d entries; English aliases %s\r\n",
         g_archive_count,g_archive_english?"enabled":"off");
    return 1;
invalid:
    if(view) UnmapViewOfFile(view);
    if(mapping) CloseHandle(mapping);
    close_archive(); g_archive_checked = 1;
    plog("# unsupported or damaged Voice.bin\r\n");
    return 0;
}

/* Import reserves the WAV header in the same allocation as the PCM. */
static int decode_prefixed(DWORD prefix, const uint8_t *data, DWORD size, DWORD rate,
                        WAVEFORMATEX *fmt, uint8_t **pcm, DWORD *pcm_size)
{
    static const int coeff[5][2] = {{0,0},{60,0},{115,-52},{98,-55},{122,-60}};
    DWORD pos, count = 0, capacity;
    int prev1 = 0, prev2 = 0;
    int16_t *samples;
    if (!size || size % 16 || size / 16 > MAX_AUDIO_BYTES / 56 || !rate || rate > 192000) return 0;
    capacity = size / 16 * 56;
    BYTE *base = HeapAlloc(GetProcessHeap(), 0, capacity + prefix);
    if (!base) return 0;
    samples = (int16_t *)(base + prefix);
    for (pos = 0; pos < size; pos += 16) {
        unsigned filter = data[pos] >> 4, shift = data[pos] & 15;
        DWORD i;
        if (data[pos + 1] == 7) break;
        if (filter > 4 || shift > 12) { HeapFree(GetProcessHeap(), 0, base); return 0; }
        /* Coefficients and scale are shared by all 28 samples. Arithmetic
         * right shift on the target x86 compiler rounds toward minus infinity. */
        int scale=4096>>shift, a=coeff[filter][0], b=coeff[filter][1];
        /* Low nibble first. Alternating the histories avoids moving both
         * predictors for every sample. Saturation is rare in speech. */
        for (i = 2; i < 16; i++) {
            int pair=data[pos+i];
            int lo=((pair&15)^8)-8, hi=((pair>>4)^8)-8;
            prev2=lo*scale+((prev1*a+prev2*b)>>6);
            if((unsigned)(prev2+32768)>65535u) prev2=prev2<0?-32768:32767;
            samples[count++]=(int16_t)prev2;
            prev1=hi*scale+((prev2*a+prev1*b)>>6);
            if((unsigned)(prev1+32768)>65535u) prev1=prev1<0?-32768:32767;
            samples[count++]=(int16_t)prev1;
        }
    }
    if (!count) { HeapFree(GetProcessHeap(), 0, base); return 0; }
    ZeroMemory(fmt, sizeof *fmt);
    fmt->wFormatTag = WAVE_FORMAT_PCM; fmt->nChannels = 1; fmt->wBitsPerSample = 16;
    fmt->nSamplesPerSec = rate; fmt->nBlockAlign = 2; fmt->nAvgBytesPerSec = rate * 2;
    *pcm = base; *pcm_size = count * 2;
    return 1;
}

static int decode_adpcm(const uint8_t *data, DWORD size, DWORD rate,
                        WAVEFORMATEX *fmt, uint8_t **pcm, DWORD *pcm_size)
{
    return decode_prefixed(0,data,size,rate,fmt,pcm,pcm_size);
}

static unsigned imported_count;
static int imported_english;
static char imported_names[4216][32];

static int load_loose_path(const char *path, WAVEFORMATEX *fmt, uint8_t **storage,
                      uint8_t **pcm, DWORD *pcm_size)
{
    HANDLE file;
    DWORD size, high;
    uint8_t *buf;
    int ok;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    size = GetFileSize(file, &high);
    if (high || size < 12 || size > MAX_AUDIO_BYTES) { CloseHandle(file); return 0; }
    buf = HeapAlloc(GetProcessHeap(), 0, size);
    DWORD got;
    if (!buf || !ReadFile(file,buf,size,&got,NULL) || got!=size) {
        if (buf) HeapFree(GetProcessHeap(), 0, buf);
        CloseHandle(file); return 0;
    }
    CloseHandle(file);
    if (pcm_chunks(buf, size, fmt, pcm, pcm_size)) { *storage = buf; return 1; }
    ok = 0;
    if (size >= 48 && !memcmp(buf, "VAGp", 4)) {
        DWORD bytes = be32(buf + 12);
        if (bytes <= size - 48)
            ok = decode_adpcm(buf + 48, bytes, be32(buf + 16), fmt, pcm, pcm_size);
    }
    HeapFree(GetProcessHeap(), 0, buf);
    if (ok) *storage = *pcm;
    return ok;
}

static int load_loose(const char *name,WAVEFORMATEX *fmt,uint8_t **storage,
                      uint8_t **pcm,DWORD *pcm_size)
{
    char path[MAX_PATH];
    return voice_path(path,name) && load_loose_path(path,fmt,storage,pcm,pcm_size);
}

static int voice_lookup(const char *name,int english,int aliases_only)
{
    DWORD i, id = 0;
    const char *p;
    char key[17];
    /* Explicit native English IDs are available for auditing/custom mappings;
     * ordinary ps2_ID names retain their canonical Japanese identity. */
    if (english && !_strnicmp(name,"en_ps2_",7)) {
        p=name+7;
        if(*p<'0' || *p>'9') return -1;
        while(*p>='0' && *p<='9') {
            id=id*10+(*p++-'0');
            if(id>4172) return -1;
        }
        return id && (!_stricmp(p,".wav") || !_stricmp(p,".wa"))?(int)id-1:-1;
    }
    if (!_strnicmp(name, "ps2_", 4)) {
        p = name + 4;
        if (*p < '0' || *p > '9') return -1;
        while (*p >= '0' && *p <= '9') {
            id = id * 10 + (*p++ - '0');
            if (id > ((english || aliases_only)?4216:g_archive_count)) return -1;
        }
        if (id && (!_stricmp(p, ".wav") || !_stricmp(p, ".wa")))
            return english?(int)english_aliases[id-1].english_id-1:(int)id-1;
        return -1;
    }
    ZeroMemory(key, sizeof key); strncpy(key, name, 16);
    unsigned bucket=name_bucket(key);
    if(english || aliases_only) {
        /* Check canonical names BEFORE raw English headers: some headers have
         * the same name but refer to a different line. Preserve last-name wins. */
        InitOnceExecuteOnce(&alias_once,index_aliases,NULL,NULL);
        for(i=alias_heads[bucket];i;i=alias_next[i-1])
            if(english_aliases[i-1].name[0] && !_stricmp(key,english_aliases[i-1].name))
                return english?(int)english_aliases[i-1].english_id-1:(int)i-1;
    }
    if(aliases_only) return -1;
    /* Legacy extraction overwrote repeated header names. Explicit ps2_ID names
     * avoid that ambiguity; legacy names deterministically select the last. */
    if(!g_archive_count) return -1;
    for (i=clip_heads[bucket];i;i=clip_next[i-1])
        if (g_archive_clips[i-1].name[0] && !_stricmp(key, g_archive_clips[i-1].name)) return (int)i-1;
    return -1;
}

static int archive_lookup(const char *name)
{
    if(!open_archive()) return -1;
    return voice_lookup(name,g_archive_english,0);
}

static int load_voice_audio(const char *name, WAVEFORMATEX *fmt, uint8_t **storage,
                            uint8_t **pcm, DWORD *pcm_size)
{
    char alias[64];
    int len = lstrlenA(name), idx;
    uint8_t *adpcm;
    ArchiveClip *clip;
    int ok;
    if(imported_count) {
        char file[MAX_PATH];
        idx=voice_lookup(name,imported_english,1);
        if(idx<0 && len>3 && len<(int)sizeof alias-1 && !_stricmp(name+len-3,".wa")) {
            lstrcpyA(alias,name);
            lstrcatA(alias,"v");
            idx=voice_lookup(alias,imported_english,1);
        }
        if(idx>=0 && (unsigned)idx<imported_count) {
            wsprintfA(file,"%svoice\\%s\\%s",g_dir,imported_english?"en":"jp",imported_names[idx]);
            if(load_loose_path(file,fmt,storage,pcm,pcm_size)) return 1;
        }
        /* An installed JP loose set must not mask a language switch.
         * Unknown custom names can still use the old voice folder. */
        if(idx<0 && imported_english && voice_lookup(name,0,1)>=0) return 0;
    }
    if (load_loose(name, fmt, storage, pcm, pcm_size)) return 1;
    if (len < (int)sizeof alias - 1 && len > 3) {
        lstrcpyA(alias, name);
        if (len > 4 && !_stricmp(name + len - 4, ".wav")) alias[len-1] = 0;
        else if (!_stricmp(name + len - 3, ".wa")) lstrcatA(alias, "v");
        if (_stricmp(alias, name) && load_loose(alias, fmt, storage, pcm, pcm_size)) return 1;
    }
    if(imported_count && (!open_archive() || g_archive_english!=imported_english)) return 0;
    idx = archive_lookup(name);
    if (idx < 0 && len > 3 && len < (int)sizeof alias - 1 && !_stricmp(name + len - 3, ".wa")) {
        lstrcpyA(alias, name); lstrcatA(alias, "v"); idx = archive_lookup(alias);
    }
    if (idx < 0) return 0;
    clip = &g_archive_clips[idx];
    adpcm = HeapAlloc(GetProcessHeap(), 0, clip->size);
    if (!adpcm) return 0;
    ok = read_at(g_archive, clip->offset, adpcm, clip->size)
        && decode_adpcm(adpcm, clip->size, clip->rate, fmt, pcm, pcm_size);
    HeapFree(GetProcessHeap(), 0, adpcm);
    if (ok) *storage = *pcm;
    return ok;
}
