#include <windows.h>
#include <mmsystem.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>

#define SAY_CALL_SITE 0x00491C02u
#define SAY_FUNC      0x00497190u
#define WAIT_CALL_SITE 0x00491DDFu
#define WAIT_FUNC      0x004973C0u
#define TEXT_SOUND_CALL_SITE 0x0049E8C1u
#define SOUND_FUNC     0x004432A0u
#define TEXT_SOUND_ID  12
#define MAX_ENTRIES   40000
#define LOG_LIMIT     2147483647

static HANDLE g_log = INVALID_HANDLE_VALUE;
static volatile LONG g_count = 0;
static char g_dir[MAX_PATH];             /* mod folder: <exe>\ps2\ */
static char g_game_dir[MAX_PATH];        /* executable folder; proxy DLLs and ISO */
static CRITICAL_SECTION g_audio_lock;
static INIT_ONCE g_audio_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_audio_lock(PINIT_ONCE once, PVOID param, PVOID *context)
{
    (void)once; (void)param; (void)context;
    InitializeCriticalSection(&g_audio_lock);
    return TRUE;
}
static void audio_lock(void)
{
    InitOnceExecuteOnce(&g_audio_once, init_audio_lock, NULL, NULL);
    EnterCriticalSection(&g_audio_lock);
}
static void audio_unlock(void) { LeaveCriticalSection(&g_audio_lock); }
static int native_audio_inactive; /* Protected by the voice audio lock. */
static int g_paused = 0;
static int g_duck_enabled = 1;
static int g_bgm_percent = 80;
static DWORD g_autoplay_ms = 1000, g_duck_release_ms = 1100;

/* Decimal seconds, bounded to keep millisecond arithmetic safe. Invalid
 * values (including NaN/infinity) retain the documented one-second default. */
static void set_autoplay_speed(const char *value)
{
    char *end;
    double seconds = strtod(value, &end);
    while (*end == ' ' || *end == '\t') ++end;
    if (end == value || *end || !isfinite(seconds) || seconds < 0 || seconds > 600)
        seconds = 1;
    g_autoplay_ms = (DWORD)(seconds * 1000 + 0.5);
    g_duck_release_ms = (DWORD)(seconds * 1100 + 0.5);
}
static LONG g_duck_target = -194;
static int g_voiced_dialogue = 0;
static volatile LONG g_duck_db = 0;
static int g_hooks_installed = 0;
static int g_scene_ready = 0;
static int  g_volume = 100;

#define ANY_DIALOGUE_OFFSET 0xffffffffu
typedef struct { uint32_t hash, offset, scene; char wav[60]; } Entry;
static Entry *g_map = NULL;
static int g_nmap = 0;
/* One-based chains keep zero as the empty bucket. Build in reverse so equal
 * hashes retain file order and all existing scene/offset precedence rules. */
static unsigned short map_heads[8192], *map_next;
static HANDLE audio_wake;
static uint8_t *g_playing = NULL;        /* retained WAV or decoded PCM allocation until waveOut is reset */
static HWAVEOUT g_wave = NULL;
static WAVEHDR g_wave_header;
static uint32_t g_voice_owner = 0;       /* GoScript that started the current clip */
static int g_texture_voice = 0;         /* one-based texture assignment; zero for normal dialogue */
/* The tabula reader owns only one recording at a time. */
typedef struct { uint32_t owner; int number, next, end; } TabulaReading;
static TabulaReading tabula;
static int g_silent_ellipsis, g_napi_voice;
static uint32_t g_auto_owner, g_auto_boundary, g_auto_scene;
static int g_auto_enabled, g_auto_wait_logged;

uint32_t g_orig_say __asm__("_g_orig_say") = SAY_FUNC;
void say_stub(void) __asm__("_say_stub");
void on_say(uint32_t *regs) __asm__("_on_say");
uint32_t g_orig_wait __asm__("_g_orig_wait") = WAIT_FUNC;
void wait_stub(void) __asm__("_wait_stub");
void on_wait_result(uint32_t *regs) __asm__("_on_wait_result");
typedef void (__cdecl *SoundFunc)(int, int);
static SoundFunc g_orig_sound = (SoundFunc)SOUND_FUNC;

/* ---------- logging ---------- */
static void log_raw(const char *s, int n)
{
    DWORD w;
    if (g_log != INVALID_HANDLE_VALUE) WriteFile(g_log, s, (DWORD)n, &w, NULL);
}

static void plog(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    int n;
    /* Disabled logging avoids formatting as well as disk writes. */
    if (g_log == INVALID_HANDLE_VALUE) return;
    va_start(ap, fmt);
    n = wvsprintfA(buf, fmt, ap);
    va_end(ap);
    log_raw(buf, n);
}

static void init_logging(const char *ini)
{
    char value[32], path[MAX_PATH];
    GetPrivateProfileStringA("voice", "Enable logging", "true", value, sizeof value, ini);
    if (lstrcmpiA(value,"true") && lstrcmpiA(value,"1") && lstrcmpiA(value,"yes")) return;
    /* Read the option BEFORE CREATE_ALWAYS: disabled logging must neither
     * create a file nor truncate an existing diagnostic log. */
    if(strlen(g_dir)+sizeof "ys6voice.log">sizeof path) return;
    lstrcpyA(path,g_dir); lstrcatA(path,"ys6voice.log");
    g_log=CreateFileA(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
}

/* ---------- hashing: FNV-1a 32 over  lower(name) '|' decimal(idx) '|' text  ---------- */
static uint32_t fnv_bytes(uint32_t h, const uint8_t *p, int n)
{
    while (n-- > 0) { h ^= *p++; h *= 16777619u; }
    return h;
}

static uint32_t make_key(const char *name, int idx, const char *text)
{
    uint32_t h = 2166136261u;
    char num[16];
    int i;
    for (i = 0; name[i] && i < 64; i++) {
        uint8_t c = (uint8_t)name[i];
        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
        h = fnv_bytes(h, &c, 1);
    }
    h = fnv_bytes(h, (const uint8_t *)"|", 1);
    wsprintfA(num, "%d", idx);
    h = fnv_bytes(h, (const uint8_t *)num, lstrlenA(num));
    h = fnv_bytes(h, (const uint8_t *)"|", 1);
    h = fnv_bytes(h, (const uint8_t *)text, lstrlenA(text));
    return h;
}

/* ---------- loading the clip table ---------- */
#include "texture_map.h"
static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static void load_map(void)
{
    char path[MAX_PATH];
    HANDLE f;
    DWORD size, got;
    char *buf, *p, *end;
    lstrcpyA(path, g_dir);
    lstrcatA(path, "ys6voice_map.txt");
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { plog("# ys6voice_map.txt NOT FOUND\r\n"); return; }
    size = GetFileSize(f, NULL);
    if(size==INVALID_FILE_SIZE) { CloseHandle(f); return; }
    buf = (char *)HeapAlloc(GetProcessHeap(), 0, size + 1);
    if (!buf || !ReadFile(f, buf, size, &got, NULL)) {
        if(buf) HeapFree(GetProcessHeap(),0,buf);
        CloseHandle(f); return;
    }
    CloseHandle(f);
    buf[got] = 0;
    p = buf; end = buf + got;
    {
        unsigned rows=1;
        char *line;
        for(line=buf;line<end && rows<MAX_ENTRIES;line++) if(*line=='\n') rows++;
        g_map=HeapAlloc(GetProcessHeap(),0,rows*(sizeof(Entry)+sizeof(*map_next)));
        if(!g_map) { HeapFree(GetProcessHeap(),0,buf); return; }
        map_next=(unsigned short *)(g_map+rows);
    }
    while (p < end && g_nmap < MAX_ENTRIES) {
        uint32_t h = 0; int i, ok = 1, n = 0;
        if ((*p=='v' || *p=='V') && parse_texture_mapping(p,end)) goto next_map_line;
        if (end - p < 9) break;
        for (i = 0; i < 8; i++) { int v = hexval(p[i]); if (v < 0) { ok = 0; break; } h = (h << 4) | (uint32_t)v; }
        if (ok) {
            char *q = p + 8;
            uint32_t offset = ANY_DIALOGUE_OFFSET, scene = 0;
            if (*q == '@') {
                offset = 0;
                if (end - q < 10) ok = 0;
                else for (i = 1; i <= 8; i++) {
                    int v = hexval(q[i]);
                    if (v < 0) { ok = 0; break; }
                    offset = (offset << 4) | (uint32_t)v;
                }
                if (ok) q += 9;
            }
            if (ok && q < end && *q == '#') {
                if (end - q < 10 || offset == ANY_DIALOGUE_OFFSET) ok = 0;
                else for (i = 1; i <= 8; ++i) {
                    int v = hexval(q[i]);
                    if (v < 0) { ok = 0; break; }
                    scene = (scene << 4) | (uint32_t)v;
                }
                if (ok) q += 9;
            }
            if (!ok || q >= end || *q != '\t') goto next_map_line;
            q++;
            while (q < end && *q != '\r' && *q != '\n' && n < 58) g_map[g_nmap].wav[n++] = *q++;
            g_map[g_nmap].wav[n] = 0;
            g_map[g_nmap].hash = h;
            g_map[g_nmap].offset = offset;
            g_map[g_nmap].scene = scene;
            g_nmap++;
        }
next_map_line:
        while (p < end && *p != '\n') p++;
        p++;
    }
    HeapFree(GetProcessHeap(), 0, buf);
    ZeroMemory(map_heads,sizeof map_heads);
    for(int j=g_nmap-1;j>=0;j--) {
        unsigned bucket=g_map[j].hash & 8191;
        map_next[j]=map_heads[bucket];
        map_heads[bucket]=(unsigned short)(j+1);
    }
    plog("# loaded %d dialogue clip entries; texture defaults/overrides ready\r\n", g_nmap);
}

static const char *find_clip_scene(uint32_t key, uint32_t offset, uint32_t scene)
{
    /* The on-disk map may be alphabetized by filename. Scan all equal hashes:
     * exact scene wins immediately, then offset, then the generic fallback.
     * Never let file order decide which repeated dialogue occurrence plays. */
    int i;
    const char *fallback = NULL, *context = NULL;
    for (i = map_next ? (int)map_heads[key&8191]-1 : 0;
         i>=0 && i<g_nmap; i=map_next ? (int)map_next[i]-1 : i+1)
        if (g_map[i].hash == key) {
            if (g_map[i].scene) {
                if (scene == g_map[i].scene && offset == g_map[i].offset) return g_map[i].wav;
            } else if (g_map[i].offset == offset && offset != ANY_DIALOGUE_OFFSET) context = g_map[i].wav;
            else if (g_map[i].offset == ANY_DIALOGUE_OFFSET) fallback = g_map[i].wav;
        }
    return context ? context : fallback;
}

static __attribute__((unused)) const char *find_clip(uint32_t key, uint32_t offset)
{
    return find_clip_scene(key, offset, 0);
}

#ifndef PORTRAIT_DATA
#define PORTRAIT_DATA(address) ((void *)(uintptr_t)(address))
#endif

/* The scene loader uses table[current_scene * 0xe8 + 4] as its map path. */
static uint32_t scene_path_hash(const char *path)
{
    char leaf[32];
    int i, n = 0;
    for (i = 0; i < 64 && path[i]; ++i) {
        char c = path[i];
        if (c == '\\' || c == '/') { if (path[i+1]) n = 0; }
        else {
            if (n >= 31 || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                            (c >= '0' && c <= '9') || c == '_')) return 0;
            leaf[n++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
        }
    }
    if (i == 64 || n < 3 || leaf[0] != 's' || leaf[1] != '_') return 0;
    return fnv_bytes(2166136261u, (uint8_t *)leaf, n);
}

static uint32_t current_scene_hash(void)
{
    uint32_t index;
    uint8_t *table;
    const char *path;
    if (!g_scene_ready) return 0;
    index = *(uint32_t *)PORTRAIT_DATA(0x579930);
    table = *(uint8_t **)PORTRAIT_DATA(0x578bfc);
    if (!table || index >= 4096) return 0;
    path = (const char *)(table + index * 0xe8 + 4);
    return IsBadReadPtr(path, 65) ? 0 : scene_path_hash(path);
}

static uint32_t dialogue_offset(const uint8_t *script)
{
    /* Interpreter advances the word PC past opcode + four Say operands before
     * calling Say (0x491714..0x491748). XSO code begins at file offset 0x24. */
    uint32_t next_word = *(const uint32_t *)(script + 0x1b4);
    if (next_word < 5 || next_word > 0x100000) return ANY_DIALOGUE_OFFSET;
    return 0x24 + (next_word - 5) * 4;
}

/* ---------- PCM playback with an actual completion flag (no estimated timer) ---------- */
static int voice_is_active(void)
{
    DWORD flags = *(volatile DWORD *)&g_wave_header.dwFlags;
    return g_wave && g_playing && (flags & WHDR_INQUEUE) && !(flags & WHDR_DONE);
}

static void __cdecl on_text_sound(int sound_id, int volume)
{
    int suppress;
    if(sound_id!=TEXT_SOUND_ID) { g_orig_sound(sound_id,volume); return; }
    audio_lock();
    suppress = g_voiced_dialogue || g_silent_ellipsis;
    audio_unlock();
    if (suppress) return;
    g_orig_sound(sound_id, volume);
}

/* Park at most one clean, empty device between consecutive dialogue pages.
 * Keeping it separate from g_wave preserves the ownership checks in hooks. */
static HWAVEOUT spare_wave;
static DWORD spare_since;
static WAVEFORMATEX wave_format;
static DWORD expire_spare(DWORD now)
{
    if(spare_wave) {
        DWORD age=now-spare_since;
        if(age<2000) return 2000-age;
        waveOutClose(spare_wave);
        spare_wave=NULL;
    }
    return INFINITE;
}

static void stop_voice(void)
{
    audio_lock();
    g_voice_owner = 0;
    tabula=(TabulaReading){0};
    g_texture_voice = 0;
    g_auto_owner = 0;
    g_auto_wait_logged = 0;
    g_voiced_dialogue = 0;
    g_silent_ellipsis = 0;
    g_napi_voice = 0;
    if (g_wave) {
        int reusable=audio_wake && !g_paused && !spare_wave &&
                     (g_wave_header.dwFlags & WHDR_PREPARED);
        if (!(g_wave_header.dwFlags & WHDR_DONE) &&
            waveOutReset(g_wave)!=MMSYSERR_NOERROR) reusable=0;
        if ((g_wave_header.dwFlags & WHDR_PREPARED) &&
            waveOutUnprepareHeader(g_wave,&g_wave_header,sizeof g_wave_header)!=MMSYSERR_NOERROR)
            reusable=0;
        if(reusable) {
            spare_wave=g_wave;
            spare_since=GetTickCount();
            SetEvent(audio_wake);
        } else waveOutClose(g_wave);
        g_wave=NULL;
    }
    g_paused=0;
    ZeroMemory(&g_wave_header, sizeof g_wave_header);
    if (g_playing) { HeapFree(GetProcessHeap(), 0, g_playing); g_playing = NULL; }
    audio_unlock();
}

static int pcm_chunks(uint8_t *buf, DWORD size, WAVEFORMATEX *fmt,
                      uint8_t **pcm, DWORD *pcm_size)
{
    DWORD pos = 12;
    int have_fmt = 0;
    ZeroMemory(fmt, sizeof *fmt);
    *pcm = NULL; *pcm_size = 0;
    if (size < 12 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) return 0;
    while (pos <= size - 8) {
        DWORD len = *(DWORD *)(buf + pos + 4);
        if (len > size - pos - 8) return 0;
        if (!memcmp(buf + pos, "fmt ", 4)) {
            if (len < 16) return 0;
            CopyMemory(fmt, buf + pos + 8, 16);
            have_fmt = 1;
        } else if (!memcmp(buf + pos, "data", 4)) {
            *pcm = buf + pos + 8; *pcm_size = len;
        }
        pos += 8 + len;
        if (len & 1) {
            if (pos == size) break;
            pos++;
        }
    }
    return have_fmt && *pcm && *pcm_size && fmt->wFormatTag == WAVE_FORMAT_PCM
        && fmt->wBitsPerSample == 16 && (fmt->nChannels == 1 || fmt->nChannels == 2)
        && fmt->nSamplesPerSec > 0 && fmt->nSamplesPerSec <= 192000
        && fmt->nBlockAlign == fmt->nChannels * 2
        && fmt->nAvgBytesPerSec == fmt->nSamplesPerSec * fmt->nBlockAlign
        && *pcm_size % fmt->nBlockAlign == 0;
}

#include "voice_sources.h"
#include "konami.h"
#include "disc_import.h"
#include "dialogue_sounds.h"

/* Scan backward in 10 ms windows before applying the volume slider. A
 * single low-level sample is often recording noise. Require low energy
 * (RMS <= 60/32768, about -55 dBFS) AND peaks <= 256 on every channel.
 * Keep a conservative sample-level fallback for whispers and silent clips.
 * Only the queued length changes. Auto, ducking and scripted waits continue
 * to observe WHDR_DONE, with no timer estimates or source-file edits. */
static DWORD voice_playback_bytes(const WAVEFORMATEX *fmt,const uint8_t *pcm,DWORD bytes)
{
    const int16_t *samples=(const int16_t *)pcm;
    DWORD channels=fmt->nChannels,rate=fmt->nSamplesPerSec;
    DWORD frames,last,step,minimum,end,cut,limit;
    if(fmt->wFormatTag!=WAVE_FORMAT_PCM || fmt->wBitsPerSample!=16 ||
       !rate || rate>192000 || (channels!=1 && channels!=2) ||
       fmt->nBlockAlign!=channels*2 || bytes%fmt->nBlockAlign) return bytes;
    frames=bytes/fmt->nBlockAlign;
    minimum=(rate+9)/10; /* At least 100 ms of continuous quiet at the end. */
    if(frames<=minimum) return bytes;
    step=(rate+99)/100;
    last=0;
    for(end=frames;end;) {
        DWORD start=end>step ? end-step : 0;
        DWORD energy[2]={0,0};
        int loud=0;
        for(DWORD f=end;f>start && !loud;--f) {
            for(DWORD c=0;c<channels;c++) {
                int x=samples[(f-1)*channels+c];
                if(!last && (x>16 || x< -16)) last=f;
                if(x>256 || x< -256) { loud=1; break; }
                /* Peak bound keeps squared sums within 32 bits at 192 kHz. */
                energy[c]+=(DWORD)(x*x);
                if(energy[c]>3600u*(end-start)) { loud=1; break; }
            }
        }
        if(loud) break;
        end=start;
    }
    if(!last) return bytes;
    /* Preserve exact clean boundaries, including loud single-frame endings. */
    cut=frames-last>=(rate+4)/5 ? last : frames;
    if(!end || frames-end<minimum) return cut*fmt->nBlockAlign;
    if(last<=end) return last*fmt->nBlockAlign;

    /* Only ignore a noise floor following clear speech. Require several
     * strong samples nearby, so a faint whole clip or a lone tick cannot
     * authorize cutting a long quiet passage. */
    limit=end>rate/2 ? end-rate/2 : 0;
    DWORD strong=0;
    for(DWORD f=end;f>limit;--f) {
        for(DWORD c=0;c<channels;c++) {
            int x=samples[(f-1)*channels+c];
            if(x>512 || x< -512) { strong++; break; }
        }
        if(strong>=(rate+999)/1000) {
            /* Choose a low-amplitude boundary within the first 5 ms of
             * noise to avoid a click. Never extend a clean original cut. */
            DWORD best=65537;
            for(DWORD j=end;j<end+(step+1)/2 && j<frames;j++) {
                DWORD level=0;
                for(DWORD c=0;c<channels;c++)
                    level+=abs((int)samples[j*channels+c]);
                if(level<best) { best=level; cut=j+1; }
                if(!level) break;
            }
            if(cut>last) cut=last;
            break;
        }
    }
    return cut*fmt->nBlockAlign;
}

static int play_clip_locked(const char *wav)
{
    uint8_t *buf;
    uint8_t *pcm;
    DWORD pcm_size;
    WAVEFORMATEX fmt;
    MMRESULT result;
    stop_voice();
    LARGE_INTEGER start,end,freq;
    int timing=g_log!=INVALID_HANDLE_VALUE && QueryPerformanceCounter(&start);
    int loaded=load_voice_audio(wav,&fmt,&buf,&pcm,&pcm_size);
    if(timing && QueryPerformanceCounter(&end) && QueryPerformanceFrequency(&freq))
        plog("# Voice load %s %s %lu bytes %lu us\r\n",wav,loaded?"ok":"failed",
             loaded?pcm_size:0,(DWORD)((end.QuadPart-start.QuadPart)*1000000/freq.QuadPart));
    if(!loaded) return 0;
    {
        DWORD shortened=voice_playback_bytes(&fmt,pcm,pcm_size);
        if(shortened<pcm_size)
            plog("# voice tail: %s skipped %lu ms of trailing silence\r\n",wav,
                 (DWORD)((uint64_t)(pcm_size-shortened)*1000u/fmt.nAvgBytesPerSec));
        pcm_size=shortened;
    }
    if (g_volume < 100) {
        int16_t *samples = (int16_t *)pcm;
        DWORD i;
        for (i = 0; i < pcm_size / 2; i++)
            samples[i] = (int16_t)((samples[i] * g_volume) / 100);
    }
    g_playing = buf;
    int reused=spare_wave && !memcmp(&wave_format,&fmt,sizeof fmt);
    if(reused) g_wave=spare_wave;
    else if(spare_wave) waveOutClose(spare_wave);
    spare_wave=NULL;
    wave_format=fmt;
retry_device:
    if(!reused) {
        result=waveOutOpen(&g_wave,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL);
        if(result!=MMSYSERR_NOERROR) { g_wave=NULL; stop_voice(); return 0; }
    }
    g_wave_header.lpData = (LPSTR)pcm;
    g_wave_header.dwBufferLength = pcm_size;
    /* Pause before queueing so background-started lines cannot leak audio. */
    if (g_hooks_installed) {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if ((native_audio_inactive || pid != GetCurrentProcessId()) && waveOutPause(g_wave) == MMSYSERR_NOERROR)
            g_paused = 1;
    }
    result = waveOutPrepareHeader(g_wave, &g_wave_header, sizeof g_wave_header);
    if (result == MMSYSERR_NOERROR)
        result = waveOutWrite(g_wave, &g_wave_header, sizeof g_wave_header);
    if(result!=MMSYSERR_NOERROR) {
        /* Device change or backend rejection. Retry a parked device once
         * through the normal mapper, without decoding the line again. */
        if(g_wave_header.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(g_wave,&g_wave_header,sizeof g_wave_header);
        waveOutClose(g_wave); g_wave=NULL; g_paused=0;
        ZeroMemory(&g_wave_header,sizeof g_wave_header);
        if(reused) { reused=0; goto retry_device; }
        stop_voice(); return 0;
    }
    if(audio_wake) SetEvent(audio_wake);
    g_voiced_dialogue = 1;
    g_napi_voice = napi_clip_name(wav);
    return 1;
}

static void ensure_voice_start(void);
static int play_clip(const char *wav)
{
    int result;
    ensure_voice_start();
    audio_lock();
    result = play_clip_locked(wav);
    audio_unlock();
    return result;
}

static int read_auto_enabled(void); /* Read under audio_lock by the monitor. */
#include "tabula.h"
#include "audio_runtime.h"
#include "auto_advance.h"
#include "texture_voices.h"
#include "voice_menu.h"
#include "caption_draw.h"
#include "read_auto.h"

/* ---------- log helpers ---------- */
static int copy_str(char *dst, int max, const char *src)
{
    int n = 0;
    if (!src || IsBadStringPtrA(src, 1)) { dst[0] = 0; return 0; }
    while (n < max - 2 && *src) {
        if (*src == '\n') { dst[n++] = '\\'; dst[n++] = 'n'; }
        else if (*src != '\r') dst[n++] = *src;
        src++;
    }
    dst[n] = 0;
    return n;
}

/* ---------- the hook ---------- */
void __attribute__((noinline, used)) on_say(uint32_t *r)
{
    /* r = registers saved by pushal: edi,esi,ebp,esp,ebx,edx,ecx,eax */
    uint32_t esi = r[1], saved_esp = r[3], ecx = r[6];
    uint8_t *self = (uint8_t *)ecx;
    uint32_t *args = (uint32_t *)esi;
    uint32_t *stk = (uint32_t *)saved_esp;
    long n = InterlockedIncrement(&g_count);
    char name[40], shown[300];
    const char *text, *wav = NULL;
    int i;
    uint32_t offset, key, scene;
    if (IsBadReadPtr(self, 0x1b8) || IsBadReadPtr(args, 16) || IsBadReadPtr(stk, 20)) return;
    offset = dialogue_offset(self);
    text = (const char *)stk[4];
    if (!text || IsBadStringPtrA(text, 1)) { stop_voice(); return; }
    for (i = 0; i < 38 && self[0x164 + i] >= 0x20 && self[0x164 + i] < 0x7f; i++) name[i] = (char)self[0x164 + i];
    name[i] = 0;

    key = make_key(name, (int)args[3], text);
    scene = current_scene_hash();
    read_auto_begin(ecx,scene);
    if (g_nmap > 0) wav = find_clip_scene(key, offset, scene);
    /* Keep PC keys and instruction offsets. Only replace Say's display argument. */
    if (konami_enabled && wav) {
        const char *display=konami_dialogue(wav,*(int *)0x55783c,text,key,offset);
        if(display!=text) {
            stk[4]=(uint32_t)display;
            text=display;
            plog("# Konami script hash=%08X\r\n",key);
        }
    }
    audio_lock();
    if (wav) {
        if (play_clip(wav)) {
            g_voice_owner = ecx;
            auto_arm(ecx, 0, key, offset, scene, name);
        }
        else { plog("# clip could not be played: %s\r\n", wav); stop_voice(); }
    }
    else stop_voice();
    /* Retain whether this page actually obtained a voice, even after it ends. */
    read_auto_classify_page(g_voiced_dialogue && g_voice_owner==ecx,text);
    if (!g_playing && ellipsis_only(text)) {
        g_silent_ellipsis = 1;
        g_voice_owner = ecx; /* Silent pages still need dismissal ownership. */
    }
    audio_unlock();

    if (g_log != INVALID_HANDLE_VALUE && n <= LOG_LIMIT) {
        copy_str(shown, sizeof shown, text);
        plog("SAY #%ld hash=%08X off=%08X scene=%08X script=%s idx=%d speaker=%d %s | %s\r\n", n, key, offset, scene, name, (int)args[3], (int)args[0],
             wav ? wav : "(no clip)", shown);
    }
}

void __attribute__((noinline, used)) on_wait_result(uint32_t *r)
{
    /* pushal registers, saved EFLAGS, then the caller's saved ECX (GoScript). */
    audio_lock();
    if (r[7] & 0xffu) read_auto_finish(r[9]);
    if ((r[7] & 0xffu) && (g_playing || g_silent_ellipsis) && g_voice_owner == r[9]) {
        if (g_count <= LOG_LIMIT) plog("STOP dialogue dismissed\r\n");
        stop_voice();
    }
    audio_unlock();
}

/* naked stub: called instead of GoScript::Say with the same registers/stack; runs on_say, then jumps to the real function */
__asm__(
    ".text\n"
    ".globl _say_stub\n"
    "_say_stub:\n"
    "    pushal\n"
    "    movl %esp, %eax\n"
    "    pushl %eax\n"
    "    call _on_say\n"
    "    addl $4, %esp\n"
    "    popal\n"
    "    jmp *_g_orig_say\n"
    ".globl _wait_stub\n"
    "_wait_stub:\n"
    "    pushl %ecx\n"          /* retain owner across the original call */
    "    call *_g_orig_wait\n" /* original has no stack arguments */
    "    pushfl\n"
    "    pushal\n"
    "    movl %esp, %eax\n"
    "    pushl %eax\n"
    "    call _on_wait_result\n"
    "    addl $4, %esp\n"
    "    popal\n"              /* preserve the entire original return value */
    "    popfl\n"
    "    leal 4(%esp), %esp\n" /* discard saved owner without altering flags */
    "    ret\n"
);

static int install_hook(void)
{
    uint8_t *p = (uint8_t *)SAY_CALL_SITE;
    uint8_t *w = (uint8_t *)WAIT_CALL_SITE;
    uint8_t *s = (uint8_t *)TEXT_SOUND_CALL_SITE;
    SIZE_T span = WAIT_CALL_SITE + 5 - SAY_CALL_SITE; /* both calls on one page */
    DWORD old, sound_old, ignored;
    int32_t rel;
    if (IsBadReadPtr(p, 5) || p[0] != 0xE8) return 0;
    rel = *(int32_t *)(p + 1);
    if ((uint32_t)(SAY_CALL_SITE + 5 + rel) != SAY_FUNC) return 0;      /* not the exe we analysed */
    if (IsBadReadPtr(w, 5) || w[0] != 0xE8) return 0;
    if ((uint32_t)(WAIT_CALL_SITE + 5 + *(int32_t *)(w + 1)) != WAIT_FUNC) return 0;
    if (IsBadReadPtr(s, 5) || s[0] != 0xE8) return 0;
    if ((uint32_t)(TEXT_SOUND_CALL_SITE + 5 + *(int32_t *)(s + 1)) != SOUND_FUNC) return 0;
    /* Validate all sites and obtain both writable pages before patching any. */
    if (!VirtualProtect(p, span, PAGE_EXECUTE_READWRITE, &old)) return 0;
    if (!VirtualProtect(s, 5, PAGE_EXECUTE_READWRITE, &sound_old)) {
        VirtualProtect(p, span, old, &ignored);
        return 0;
    }
    *(int32_t *)(p + 1) = (int32_t)((uint32_t)&say_stub - (SAY_CALL_SITE + 5));
    *(int32_t *)(w + 1) = (int32_t)((uint32_t)&wait_stub - (WAIT_CALL_SITE + 5));
    *(int32_t *)(s + 1) = (int32_t)((uint32_t)&on_text_sound - (TEXT_SOUND_CALL_SITE + 5));
    VirtualProtect(p, span, old, &old);
    VirtualProtect(s, 5, sound_old, &ignored);
    FlushInstructionCache(GetCurrentProcess(), p, span);
    FlushInstructionCache(GetCurrentProcess(), s, 5);
    return 1;
}

#include "config_menu.h"

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char ini[MAX_PATH];
        int i;
        DisableThreadLibraryCalls(h);
        DWORD count=GetModuleFileNameA(NULL,g_game_dir,MAX_PATH);
        if(!count || count>=MAX_PATH-64) return TRUE;
        for (i = lstrlenA(g_game_dir); i > 0 && g_game_dir[i - 1] != '\\'; i--) { }
        g_config_host=!lstrcmpiA(g_game_dir+i,"config_dx9.exe");
        if(!g_config_host && lstrcmpiA(g_game_dir+i,"ys6_win_dx9.exe")) return TRUE;
        g_game_dir[i] = 0;
        if(i+4>=MAX_PATH) return TRUE;
        lstrcpyA(g_dir,g_game_dir); lstrcatA(g_dir,"ps2\\");
        if(g_config_host) { install_config_menu(); return TRUE; }
        lstrcpyA(ini, g_dir); lstrcatA(ini, "ys6voice.ini");
        init_logging(ini);
        konami_pictures=konami_enabled=konami_setting(ini);
        read_auto_load(ini);
        {
            char value[64];
            GetPrivateProfileStringA("voice", "autoplay_speed", "1", value, sizeof value, ini);
            set_autoplay_speed(value);
        }
        g_volume = (int)GetPrivateProfileIntA("voice", "volume", 100, ini);
        if (g_volume < 0) g_volume = 0;
        if (g_volume > 100) g_volume = 100;
        {
            char value[32];
            GetPrivateProfileStringA("voice", "Lower BGM volume during voices", "true", value, sizeof value, ini);
            g_duck_enabled = lstrcmpiA(value, "false") && lstrcmpiA(value, "0") && lstrcmpiA(value, "no");
        }
        g_bgm_percent = (int)GetPrivateProfileIntA("voice", "BGM volume during voices", 80, ini);
        if (g_bgm_percent < 0) g_bgm_percent = 0;
        if (g_bgm_percent > 100) g_bgm_percent = 100;
        g_duck_target = g_bgm_percent ? (LONG)(2000.0 * log10(g_bgm_percent / 100.0) - 0.5) : -10000;
        load_map();
        g_hooks_installed = install_hook();
        if (g_hooks_installed) g_auto_enabled = install_auto_hook();
        if (g_hooks_installed) install_texture_hooks();
        if (g_hooks_installed) plog("# English picture hook %s\r\n",
                                    caption_patch((BYTE *)0x4a5fa0)?"INSTALLED":"unavailable");
        if (g_hooks_installed) install_voice_menu();
        if (g_hooks_installed) read_auto_installed=install_read_auto();
        {
            static const uint8_t scene_code[] = {0x69,0xc0,0xe8,0,0,0,0x03,0x05,0xfc,0x8b,0x57,0};
            g_scene_ready = g_hooks_installed && !IsBadReadPtr((void *)0x43ed17, sizeof scene_code)
                && !memcmp((void *)0x43ed17, scene_code, sizeof scene_code);
            plog("# scene-specific lookup %s\r\n", g_scene_ready ? "enabled" : "unavailable");
        }
        if (g_hooks_installed) plog("# Music focus sync %s\r\n",install_audio_focus()?"installed":"unavailable, using foreground polling");
        if (g_hooks_installed && g_duck_enabled) install_bgm_hook();
        plog("# ys6hook audio-controls: hook %s, volume %d\r\n", g_hooks_installed ? "INSTALLED (say + completion + text sound)" : "NOT installed (unexpected exe version)", g_volume);
    }
    return TRUE;
}

#include "sound.h"
