/* Stable texture IDs also index automatic-timing records. Default clips retain
 * compatibility with older maps; explicit vNNN.dds entries override them. */
typedef struct { const char *texture; char wav[60]; } TextureVoice;
static TextureVoice g_texture_voices[] = {
    {"v100", "V_Alma_001.wav"}, {"v101", "V_Alma_002.wav"},
    {"v102", "V_Alma_004.wav"}, {"v103", "V_Alma_006.wav"},
    {"v104", "V_Alma_008.wav"}, {"v105", "V_Alma_009.wav"},
    {"v106", "V_Alma_010.wav"}, {"v107", "V_Alma_012.wav"},
    {"v140", "V_Napis_001.wav"}, {"v141", "V_Napis_002.wav"},
    {"v150", "V_Napis_005.wav"}, {"v151", "V_Napis_007.wav"},
    {"v152", "V_Napis_009.wav"}, {"v153", "V_Napis_011.wav"},
    {"v154", "V_Napis_013.wav"}, {"v155", "V_Napis_015.wav"},
    {"v156", "V_Napis_016.wav"}, {"v157", "V_Napis_018.wav"}
};

static int texture_voice_id(const char *name)
{
    char base[9];
    int i, n;
    if (!name) return 0;
    for (n = 0; n < 9; ++n) {
        if (IsBadReadPtr(name+n, 1)) return 0;
        base[n] = name[n];
        if (!base[n]) break;
    }
    if (n == 9) return 0;
    if (n == 8 && !lstrcmpiA(base+4, ".dds")) base[4] = 0;
    else if (n != 4) return 0;
    for (i = 0; i < (int)(sizeof g_texture_voices / sizeof g_texture_voices[0]); ++i)
        if (!lstrcmpiA(base, g_texture_voices[i].texture)) return i+1;
    return 0;
}

/* Named rows coexist with HASH rows in ys6voice_map.txt. Bound every read to
 * this line; reject overlong/empty values rather than silently truncating them. */
static int parse_texture_mapping(const char *line, const char *end)
{
    char name[9];
    const char *value, *finish;
    int id, length;
    if (end-line < 9 || line[8]!='\t') return 0;
    CopyMemory(name,line,8);name[8]=0;
    id=texture_voice_id(name);
    if (!id) return 0;
    value=line+9;finish=value;
    while (finish<end && *finish!='\r' && *finish!='\n') ++finish;
    length=(int)(finish-value);
    if (length>0 && length<59) {
        char wav[60];
        CopyMemory(wav,value,length);wav[length]=0;
        if (!strpbrk(wav,"\\/:\t") && !strstr(wav,".."))
            lstrcpyA(g_texture_voices[id-1].wav,wav);
    }
    return 1;
}

