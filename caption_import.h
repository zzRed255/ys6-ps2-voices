/* US ENDATA/SCENE/Data.ysd. Each group contains adjacent indexed TEX
 * resources in one zlib stream. Only offsets and checksums ship. */
typedef struct { DWORD start,packed,skip,first,count; } CaptionGroup;
static const CaptionGroup caption_groups[]={
    {177393664,1866635,1313616,110,5},
    {324636672,2790817,5413376,100,8},
    {341946368,2237955,5223456,140,2},
    {346310656,1790936,2040400,150,8},
};
static const DWORD caption_crc[]={
    0xf9818adcu,0xe0d72918u,0x372daaf5u,0xf49bf12eu,0xe868088eu,
    0x8fa5fc6du,0x2c0335a3u,0x0a302d24u,0x75b52bc9u,0xc887d845u,
    0x628501e2u,0x8bf004d8u,0xecf37313u,0xafd9a5e2u,0xd73b99ffu,
    0xefad0281u,0xfb4bf80fu,0x31002cbfu,0xabd92ea9u,0xf47f0662u,
    0x6afc7f12u,0xdd2897f6u,0xe6690d4au,
};
#define ALL_CAPTIONS ((1u<<CAPTION_COUNT)-1)

static DWORD caption_missing(void)
{
    char path[MAX_PATH];
    DWORD mask=0,index=0;
    for(unsigned g=0;g<sizeof caption_groups/sizeof *caption_groups;g++) {
        const CaptionGroup *group=caption_groups+g;
        for(unsigned j=0;j<group->count;j++,index++) {
            wsprintfA(path,"%sassets\\v%lu.dds",g_dir,group->first+j);
            if(!disc_exists(path)) mask|=1u<<index;
        }
    }
    return mask;
}

/* TEX stores 8-bit palette indices in scanline order. PS2 palette banks
 * swap bits 3 and 4, and alpha 128 represents full opacity. Write a
 * single uncompressed A8R8G8B8 mip so the PC can use its native layout. */
static void caption_decode(DWORD *dds,const BYTE *tex,DWORD width,DWORD height)
{
    DWORD palette[256];
    ZeroMemory(dds,128);
    dds[0]=0x20534444; dds[1]=124; dds[2]=0x100f;
    dds[3]=height; dds[4]=width; dds[5]=width*4;
    dds[19]=32; dds[20]=0x41; dds[22]=32;
    dds[23]=0xff0000; dds[24]=0xff00; dds[25]=0xff; dds[26]=0xff000000;
    dds[27]=0x1000;
    for(unsigned j=0;j<256;j++) {
        unsigned k=(j&~24u)|((j&8)<<1)|((j&16)>>1);
        const BYTE *p=tex+128+4*k;
        DWORD alpha=min(255u,2u*p[3]);
        palette[j]=(alpha<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
    }
    for(unsigned i=0;i<width*height;i++) dds[32+i]=palette[tex[1152+i]];
}

static int caption_inflate(z_stream *z,BYTE *output,DWORD size)
{
    z->next_out=output;
    z->avail_out=size;
    int status=inflate(z,Z_NO_FLUSH);
    return (status==Z_OK || status==Z_STREAM_END) && !z->avail_out;
}

static int caption_group(DiscPlan *plan,const CaptionGroup *group,unsigned index,DWORD mask)
{
    int large=group->first==110;
    DWORD width=large?1024:512,height=large?512:64;
    DWORD tex_size=1152+width*height,dds_size=128+4*width*height;
    DiscImage *disc=&plan->image;
    z_stream z={0};
    int ok=0;
    BYTE *data=HeapAlloc(GetProcessHeap(),0,group->packed+tex_size+dds_size+3);
    if(!data) return 0;
    BYTE *tex=data+((group->packed+3)&~3u);
    DWORD *dds=(DWORD *)(void *)(tex+tex_size);
    if(!disc_read(disc,disc->script.pos+group->start,data,group->packed) ||
       inflateInit(&z)!=Z_OK) goto done;
    z.next_in=data;
    z.avail_in=group->packed;
    for(DWORD left=group->skip;left;) {
        DWORD n=min(left,tex_size);
        if(!caption_inflate(&z,tex,n)) goto end;
        left-=n;
        disc_yield();
    }
    for(unsigned j=0;j<group->count;j++,index++) {
        char path[MAX_PATH];
        if(!caption_inflate(&z,tex,tex_size)) goto end;
        if(!(mask&(1u<<index))) continue;
        if(crc32(0,tex,tex_size)!=caption_crc[index]) goto end;
        caption_decode(dds,tex,width,height);
        wsprintfA(path,"%sassets\\v%lu.dds",g_dir,group->first+j);
        int before=disc_missing+disc_changed;
        if(!disc_save(path,dds,dds_size)) goto end;
        if(disc_mode==DISC_VERIFY && before!=disc_missing+disc_changed)
            plan->pictures|=1u<<index;
        disc_progress("English pictures",index+1,CAPTION_COUNT);
    }
    ok=1;
end:
    inflateEnd(&z);
done:
    HeapFree(GetProcessHeap(),0,data);
    return ok;
}

static int caption_import(DiscPlan *plan,DWORD mask)
{
    char path[MAX_PATH];
    wsprintfA(path,"%sassets",g_dir);
    if(disc_mode!=DISC_VERIFY && !disc_folder(path)) return 0;
    unsigned index=0;
    for(unsigned g=0;g<sizeof caption_groups/sizeof *caption_groups;g++) {
        const CaptionGroup *group=caption_groups+g;
        DWORD bits=((1u<<group->count)-1)<<index;
        if((mask&bits) && !caption_group(plan,group,index,mask)) return 0;
        index+=group->count;
    }
    return 1;
}
