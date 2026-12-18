#include <assert.h>
#include "../main.c"
int main(void){
 char dir[MAX_PATH],ini[MAX_PATH],log[MAX_PATH],old[MAX_PATH];
 wsprintfA(dir,"build\\logtest-%lu",GetCurrentProcessId());
 assert(CreateDirectoryA(dir,NULL));
 wsprintfA(g_game_dir,"%s\\",dir);
 wsprintfA(g_dir,"%s\\ps2",dir);
 assert(CreateDirectoryA(g_dir,NULL));
 lstrcatA(g_dir,"\\");
 wsprintfA(ini,"%sys6voice.ini",g_dir);
 wsprintfA(log,"%sys6voice.log",g_dir);
 wsprintfA(old,"%sys6voice.log",g_game_dir);
 init_logging(ini);
 assert(g_log!=INVALID_HANDLE_VALUE && disc_exists(log) && !disc_exists(old));
 log_raw("test",4);
 assert(GetFileSize(g_log,NULL)==4);
 CloseHandle(g_log);
 g_log=INVALID_HANDLE_VALUE;
 assert(WritePrivateProfileStringA("voice","Enable logging","false",ini));
 init_logging(ini);
 assert(g_log==INVALID_HANDLE_VALUE);
 WIN32_FILE_ATTRIBUTE_DATA attr;
 assert(GetFileAttributesExA(log,GetFileExInfoStandard,&attr) && attr.nFileSizeLow==4);
 assert(WritePrivateProfileStringA("voice","Enable logging","true",ini));
 init_logging(ini);
 assert(g_log!=INVALID_HANDLE_VALUE && GetFileSize(g_log,NULL)==0);
 CloseHandle(g_log);
 return 0;
}