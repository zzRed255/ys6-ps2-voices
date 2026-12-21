#include <stdio.h>
#include <assert.h>
#include "../main.c"
int main(int argc,char **argv){
 char script[MAX_PATH],a[MAX_PATH],b[MAX_PATH],c[MAX_PATH],bak[MAX_PATH];
 assert(argc==3);
 assert(GetFullPathNameA(argv[1],MAX_PATH,g_game_dir,NULL)<MAX_PATH-2);
 assert(GetFullPathNameA(argv[2],MAX_PATH,g_dir,NULL)<MAX_PATH-64);
 lstrcatA(g_game_dir,"\\");lstrcatA(g_dir,"\\");
 assert(CreateDirectoryA(g_dir,NULL));
 assert(disc_run(DISC_VERIFY,0)==1 && disc_missing==8391+CAPTION_COUNT && !disc_changed);
 assert(pending);
 disc_release(); /* User chose No. A stale repair must not run. */
 assert(disc_run(DISC_REPAIR,0)<0 && !disc_fixed);
 assert(disc_import(0)==1 && !pending);
 assert(disc_import(0)==1);
 wsprintfA(a,"%svoice\\jp\\V_Sia_019.wav",g_dir);
 wsprintfA(b,"%svoice\\en\\voices.idx",g_dir);
 wsprintfA(c,"%svoice\\jp\\V_Sia_020.wav",g_dir);
 wsprintfA(script,"%s%s",g_dir,SCRIPT_FILE);
 assert(script_load());
 fputs("Checking damaged script detection\n",stdout);
 FILE *damage=fopen(script,"r+b");assert(damage);
 assert(!fseek(damage,16,SEEK_SET)); int original=fgetc(damage);
 assert(original!=EOF && !fseek(damage,16,SEEK_SET));
 fputc(original^1,damage);fclose(damage);
 assert(!script_load());
 assert(DeleteFileA(a));
 FILE *f=fopen(b,"wb");assert(f);fputs("bad",f);fclose(f);
 f=fopen(c,"r+b");assert(f);fputs("bad",f);fclose(f);
 assert(disc_run(DISC_VERIFY,0)==1 && disc_missing==1 && disc_changed==3 && !disc_fixed);
 assert(!disc_exists(a));
 assert(pending && pending->script && pending->packs[1].dirty[disc_counts[1]]);
 unsigned flagged=0;
 for(int en=0;en<2;en++)
    for(unsigned i=0;i<=disc_counts[en];i++) flagged+=pending->packs[en].dirty[i];
 assert(flagged==3 && !compare_buf);
 assert(disc_run(DISC_REPAIR,0)==1 && disc_fixed==4 && !pending && script_load());
 wsprintfA(bak,"%s.001.bak",script);assert(disc_exists(bak));
 wsprintfA(bak,"%s.001.bak",c);assert(disc_exists(bak));
 wsprintfA(bak,"%s.001.bak",b);assert(disc_exists(bak));
 assert(disc_run(DISC_VERIFY,0)==1 && !disc_missing && !disc_changed && !pending);
 puts("PASS verify missing install, import, full verification, repair, backups, recheck");
}
