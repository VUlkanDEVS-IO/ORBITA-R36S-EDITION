#define _POSIX_C_SOURCE 200809L
#include "runtime_log.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/utsname.h>

static FILE *g_log;
static void log_line(const char *level,const char *message){
    time_t now=time(NULL);struct tm tmv;char stamp[32]="unknown";
    if(localtime_r(&now,&tmv))strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M:%S",&tmv);
    FILE *out=g_log?g_log:stderr;
    fprintf(out,"[%s] [%s] %s\n",stamp,level?level:"INFO",message?message:"");
    fflush(out);
    if(g_log){fprintf(stderr,"[ORBITA] [%s] %s\n",level?level:"INFO",message?message:"");fflush(stderr);}
}
void orbita_log(const char *level,const char *fmt,...){
    char message[1024];va_list ap;va_start(ap,fmt);vsnprintf(message,sizeof(message),fmt,ap);va_end(ap);log_line(level,message);
}
static void log_env(const char *key){const char *v=getenv(key);orbita_log("ENV","%s=%s",key,(v&&*v)?v:"(unset)");}
static void log_path(const char *p){struct stat st;if(stat(p,&st)==0)orbita_log("DEVICE","%s exists mode=%o",p,(unsigned)(st.st_mode&0777));else orbita_log("DEVICE","%s unavailable",p);}
static void log_meminfo(void){
    FILE *f=fopen("/proc/meminfo","r");if(!f){orbita_log("WARN","/proc/meminfo unavailable");return;}
    char line[256];while(fgets(line,sizeof(line),f)){if(strncmp(line,"MemTotal:",9)==0||strncmp(line,"MemAvailable:",13)==0||strncmp(line,"SwapTotal:",10)==0||strncmp(line,"SwapFree:",9)==0)orbita_log("MEM","%s",line);}
    fclose(f);
}
void orbita_log_init(void){
    const char *home=getenv("ORBITA_HOME");char dir[512],path[640];
    if(home&&*home)snprintf(dir,sizeof(dir),"%s/logs",home);
    else {const char *h=getenv("HOME");snprintf(dir,sizeof(dir),"%s/.config/orbita/logs",(h&&*h)?h:"/tmp");}
    if(mkdir(dir,0755)!=0){/* Existing directory is expected. */}
    snprintf(path,sizeof(path),"%s/orbita-runtime.log",dir);
    g_log=fopen(path,"a");
    log_line("INFO","========== ORBITA R36S runtime start ==========");
    orbita_log("INFO","PID=%ld build=0.6.0 target=RK3326/AArch64 display=640x480",(long)getpid());
    struct utsname u;if(uname(&u)==0)orbita_log("SYSTEM","kernel=%s release=%s machine=%s",u.sysname,u.release,u.machine);
    log_env("SDL_VIDEODRIVER");log_env("SDL_RENDER_DRIVER");log_env("SDL_AUDIODRIVER");
    log_env("SDL_GAMECONTROLLERCONFIG");log_env("ORBITA_DATA_DIR");
    log_path("/dev/dri/card0");log_path("/dev/dri/renderD128");log_path("/dev/mali0");log_path("/dev/fb0");
    log_meminfo();
    if(!g_log)log_line("ERROR","Could not open runtime log; continuing on stderr");
}
void orbita_log_sdl_renderer(SDL_Window *window,SDL_Renderer *renderer){
    const char *driver=SDL_GetCurrentVideoDriver();
    orbita_log("SDL","video_driver=%s displays=%d",driver?driver:"(none)",SDL_GetNumVideoDisplays());
    if(window){int w=0,h=0;Uint32 flags=SDL_GetWindowFlags(window);SDL_GetWindowSize(window,&w,&h);orbita_log("SDL","window=%dx%d flags=0x%08x",w,h,(unsigned)flags);}
    SDL_DisplayMode mode;if(SDL_GetCurrentDisplayMode(0,&mode)==0)orbita_log("SDL","display_mode=%dx%d refresh=%d format=%s",mode.w,mode.h,mode.refresh_rate,SDL_GetPixelFormatName(mode.format));else orbita_log("WARN","display mode query failed: %s",SDL_GetError());
    if(renderer){SDL_RendererInfo info;memset(&info,0,sizeof(info));if(SDL_GetRendererInfo(renderer,&info)==0){orbita_log("RENDER","name=%s flags=0x%08x max_texture=%dx%d formats=%u",info.name?info.name:"(unknown)",info.flags,info.max_texture_width,info.max_texture_height,info.num_texture_formats);for(Uint32 i=0;i<info.num_texture_formats&&i<8;i++)orbita_log("RENDER","texture_format[%u]=%s",i,SDL_GetPixelFormatName(info.texture_formats[i]));}else orbita_log("ERROR","SDL_GetRendererInfo failed: %s",SDL_GetError());}
    else orbita_log("ERROR","renderer pointer is NULL");
}
void orbita_log_close(void){log_line("INFO","========== ORBITA runtime shutdown ==========");if(g_log){fclose(g_log);g_log=NULL;}}
