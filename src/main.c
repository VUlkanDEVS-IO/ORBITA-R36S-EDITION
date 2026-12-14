#define _POSIX_C_SOURCE 200809L
#include <SDL.h>
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "orbita_core.h"
#include "auth/msa_auth.h"
#include "catalog/catalog.h"
#include "stb_image.h"
#include "runtime_log.h"

#define W 640
#define H 480
static const unsigned char font[37][5] = {
{0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},
{0x3e,0x41,0x49,0x49,0x7a},{0x7f,0x08,0x08,0x08,0x7f},{0x00,0x41,0x7f,0x41,0x00},
{0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
{0x7f,0x02,0x0c,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
{0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},
{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},
{0x1f,0x20,0x40,0x20,0x1f},{0x7f,0x20,0x18,0x20,0x7f},{0x63,0x14,0x08,0x14,0x63},
{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},
{0x3e,0x45,0x49,0x51,0x3e},{0x00,0x42,0x7f,0x40,0x00},{0x62,0x51,0x49,0x49,0x46},
{0x22,0x41,0x49,0x49,0x36},{0x18,0x14,0x12,0x7f,0x10},{0x2f,0x49,0x49,0x49,0x31},
{0x3e,0x49,0x49,0x49,0x32},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
{0x26,0x49,0x49,0x49,0x3e},{0x00,0x00,0x08,0x08,0x08}
};
static SDL_Renderer *ren;
static SDL_Color white={235,241,250,255}, muted={139,154,176,255}, cyan={47,205,220,255};
static int selected=0, page=0, audio_ready=0, controller_count=0, core_status=-1;
static Sint16 axes[SDL_CONTROLLER_AXIS_MAX]={0};
static SDL_AudioDeviceID audio_device=0;
static int catalog_cursor=0;
static unsigned long long render_frames=0;
static int last_auth_log_state=-1;
static char last_input_event[80]="AGUARDANDO BOTAO";
static char catalog_query[64]={0};
static int search_mode=0,search_key_cursor=0;
static SDL_Texture *catalog_texture=NULL;
static char catalog_texture_id[24]={0};
static void rect(int x,int y,int w,int h,SDL_Color c){SDL_SetRenderDrawColor(ren,c.r,c.g,c.b,c.a);SDL_Rect r={x,y,w,h};SDL_RenderFillRect(ren,&r);}
static void txt(int x,int y,const char*s,int scale,SDL_Color c){
 SDL_SetRenderDrawColor(ren,c.r,c.g,c.b,c.a);
 for(;*s;s++,x+=6*scale){char ch=*s; if(ch>='a'&&ch<='z')ch-=32;int ix=ch>='A'&&ch<='Z'?ch-'A':(ch>='0'&&ch<='9'?26+ch-'0':(ch=='-'?36:37));
 for(int col=0;col<5;col++)for(int row=0;row<7;row++)if(ix<37 && (font[ix][col]&(1u<<row))){SDL_Rect p={x+col*scale,y+row*scale,scale,scale};SDL_RenderFillRect(ren,&p);}}
}
static int wifi_seen(void){struct ifaddrs *a=NULL;int ok=0;if(getifaddrs(&a))return 0;for(struct ifaddrs*p=a;p;p=p->ifa_next)if(p->ifa_name && (strstr(p->ifa_name,"wlan")||strstr(p->ifa_name,"wl")))if(p->ifa_addr&&p->ifa_addr->sa_family==AF_INET)ok=1;freeifaddrs(a);return ok;}
static int internet_ok(void){struct addrinfo h={0},*r=NULL;h.ai_socktype=SOCK_STREAM;h.ai_family=AF_INET;int ok=getaddrinfo("example.com","443",&h,&r)==0;if(r)freeaddrinfo(r);return ok;}

static int catalog_item(int page,int index,oc_game_t*out){
 if(page==2)return oc_get_favorite(index,out);
 if(page==7)return oc_get_recent(index,out);
 if(page==1&&catalog_query[0])return oc_search_get(catalog_query,index,out);
 return oc_get(index,out);
}
static int catalog_items(int page){return page==2?oc_count_favorites():page==7?oc_count_recent():(page==1&&catalog_query[0]?oc_search_count(catalog_query):oc_count());}
static void catalog_cover(const char*product){
 if(catalog_texture&&strcmp(catalog_texture_id,product)==0)return;
 if(catalog_texture){SDL_DestroyTexture(catalog_texture);catalog_texture=NULL;catalog_texture_id[0]=0;}
 unsigned char*jpg=NULL;size_t n=0;if(oc_cover_read(product,&jpg,&n)!=0)return;
 int w=0,h=0,channels=0;unsigned char*pixels=stbi_load_from_memory(jpg,(int)n,&w,&h,&channels,3);free(jpg);
 if(!pixels)return;
 SDL_Surface*surface=SDL_CreateRGBSurfaceWithFormatFrom(pixels,w,h,24,w*3,SDL_PIXELFORMAT_RGB24);
 if(surface){catalog_texture=SDL_CreateTextureFromSurface(ren,surface);SDL_FreeSurface(surface);}
 stbi_image_free(pixels);
 if(catalog_texture)snprintf(catalog_texture_id,sizeof(catalog_texture_id),"%s",product);
}

static void draw_virtual_keyboard(void){
 static const char*keys[32]={"A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z","SPACE","BACK","CLEAR","DONE","",""};
 txt(214,165,"BUSCA:",1,cyan);txt(270,165,catalog_query[0]?catalog_query:"_",1,white);
 for(int i=0;i<32;i++){int col=i%8,row=i/8,x=207+col*50,y=195+row*43;
  rect(x,y,45,35,i==search_key_cursor?(SDL_Color){35,105,122,255}:(SDL_Color){29,42,61,255});
  txt(x+5,y+12,keys[i],1,i==search_key_cursor?cyan:white);
 }
 txt(214,385,"D-PAD: ESCOLHER  A: DIGITAR  B: FECHAR",1,muted);
}

static void draw_catalog_page(int page){
 rect(194,125,425,300,(SDL_Color){20,31,49,255});
 if(page==1&&search_mode){draw_virtual_keyboard();return;}
 int count=catalog_items(page);if(count<1){txt(214,155,"NENHUM JOGO NO CACHE",2,cyan);txt(214,205,"Y: ATUALIZAR CATALOGO",1,white);txt(214,250,oc_message(),1,muted);return;}
 if(catalog_cursor>=count)catalog_cursor=count-1;if(catalog_cursor<0)catalog_cursor=0;
 oc_game_t g;if(!catalog_item(page,catalog_cursor,&g))return;
 catalog_cover(g.product);
 if(catalog_texture){SDL_Rect dst={214,145,126,189};SDL_RenderCopy(ren,catalog_texture,NULL,&dst);}
 char title_line[36];snprintf(title_line,sizeof(title_line),"%.31s",g.name);txt(356,150,title_line,2,white);
 txt(356,190,g.favorite?"FAVORITO: SIM":"FAVORITO: NAO",1,g.favorite?cyan:muted);
 char line[64];snprintf(line,sizeof(line),"JOGO %d DE %d",catalog_cursor+1,count);txt(356,220,line,1,muted);
 txt(356,260,"X: FAVORITAR",1,cyan);txt(356,285,"A: MARCAR RECENTE",1,white);
 txt(214,345,"BUSCA:",1,cyan);txt(270,345,catalog_query[0]?catalog_query:"TECLADO USB",1,white);
 txt(214,375,oc_message(),1,muted);
 txt(214,405,"X: FAVORITO  Y: ATUALIZAR  A: RECENTE",1,white);
}

static void draw(void){
 SDL_SetRenderDrawColor(ren,10,15,25,255);SDL_RenderClear(ren);
 rect(0,0,W,58,(SDL_Color){17,26,42,255});rect(0,56,W,2,cyan);
 txt(22,17,"ORBITA",4,white);txt(195,23,"R36S EDITION  BUILD 0.6",1,muted);
 rect(18,78,150,382,(SDL_Color){17,25,40,255});
 const char*nav[]={"HOME","CATALOGO","FAVORITOS","REDE","CONTROLES","ENGINE","LOGIN","RECENTES"};
 for(int i=0;i<8;i++){int y=104+i*57;if(selected==i){rect(27,y-8,132,38,(SDL_Color){28,67,82,255});rect(27,y-8,3,38,cyan);}txt(42,y,nav[i],1,selected==i?cyan:white);}
 txt(195,88,page==0?"PAINEL DO SISTEMA":page==1?"CATALOGO":page==2?"FAVORITOS":page==3?"CONECTIVIDADE":page==4?"MAPEAMENTO DE CONTROLES":page==5?"NUCLEO ORBITA":page==6?"LOGIN MICROSOFT":"JOGOS RECENTES",2,white);
 if(page==0){
  rect(194,125,425,112,(SDL_Color){20,31,49,255});txt(214,146,"EXECUCAO NATIVA ARM64",2,cyan);txt(214,180,"RK3326 / AARCH64",1,white);txt(214,203,"GRAFICOS SDL2 / KMSDRM",1,muted);
  rect(194,252,204,100,(SDL_Color){20,31,49,255});txt(210,270,"WIFI OTG",1,muted);txt(210,300,wifi_seen()?"ADAPTADOR OK":"NAO DETECTADO",2,wifi_seen()?cyan:muted);
  rect(414,252,205,100,(SDL_Color){20,31,49,255});txt(430,270,"INTERNET",1,muted);txt(430,300,internet_ok()?"ONLINE":"OFFLINE",2,internet_ok()?cyan:muted);
  rect(194,368,425,62,(SDL_Color){20,31,49,255});txt(211,382,"BETA 0.5 - CATALOGO XCLOUD",1,white);txt(211,405,"STREAMING E JOGOS NATIVOS: EM DESENVOLVIMENTO",1,muted);
 } else if(page==1||page==2||page==7){draw_catalog_page(page);
 } else if(page==3){rect(194,125,425,230,(SDL_Color){20,31,49,255});txt(214,150,"REDE DO ARKOS",2,cyan);txt(214,195,wifi_seen()?"INTERFACE WIFI DETECTADA":"INTERFACE WIFI NAO ENCONTRADA",1,white);txt(214,230,internet_ok()?"DNS E INTERNET OK":"SEM RESOLUCAO DNS",1,white);txt(214,285,"O ORBITA USA A REDE DO SISTEMA",1,muted);}
 else if(page==4){rect(194,125,425,230,(SDL_Color){20,31,49,255});txt(214,145,"SDL2 - CONTROLES",2,cyan);
  char line[80];snprintf(line,sizeof(line),"CONTROLES CONECTADOS: %d",controller_count);txt(214,180,line,1,white);
  snprintf(line,sizeof(line),"LEFT X:%d Y:%d",(int)axes[SDL_CONTROLLER_AXIS_LEFTX],(int)axes[SDL_CONTROLLER_AXIS_LEFTY]);txt(214,210,line,1,white);
  snprintf(line,sizeof(line),"RIGHT X:%d Y:%d",(int)axes[SDL_CONTROLLER_AXIS_RIGHTX],(int)axes[SDL_CONTROLLER_AXIS_RIGHTY]);txt(214,238,line,1,white);
  txt(214,280,"DEADZONE INICIAL: 12000",1,muted);txt(214,310,"A CONFIRMA  B VOLTA  START HOME",1,muted);txt(214,340,last_input_event,1,cyan);
 } else if(page==5){rect(194,125,425,230,(SDL_Color){20,31,49,255});txt(214,145,"ORBITA PORTABLE CORE",2,cyan);
  txt(214,180,core_status==0?"HTTP PARSER: OK":"HTTP PARSER: FALHOU",1,core_status==0?cyan:white);
  txt(214,205,core_status==0?"GAMEPAD PROTOCOL: OK":"GAMEPAD PROTOCOL: FALHOU",1,core_status==0?cyan:white);
  txt(214,230,core_status==0?"H264 RTP JITTER: OK":"H264 RTP JITTER: FALHOU",1,core_status==0?cyan:white);
  txt(214,275,"TRANSPORTE LINUX POSIX INTEGRADO",1,white);
  txt(214,310,"LOGIN MICROSOFT / CATALOGO INTEGRADOS",1,muted);
 } else if(page==6){msa_status_t st;msa_auth_get_status(&st);if((int)st.state!=last_auth_log_state){orbita_log("AUTH","state=%d status=%s",(int)st.state,st.error[0]?st.error:st.message);last_auth_log_state=(int)st.state;}rect(194,125,425,300,(SDL_Color){20,31,49,255});
  txt(214,145,"CONTA MICROSOFT / XBOX",2,cyan);
  const char *state=st.state==MSA_IDLE?"NAO CONECTADO":st.state==MSA_REQUESTING?"CONECTANDO...":st.state==MSA_WAITING?"AGUARDANDO AUTORIZACAO":st.state==MSA_XBOX_USER?"AUTORIZANDO XBOX LIVE":st.state==MSA_XSTS?"VALIDANDO XSTS":st.state==MSA_AUTHENTICATED?"AUTENTICADO":st.state==MSA_CANCELLED?"CANCELADO":"FALHA NO LOGIN";
  txt(214,180,state,1,white);
  txt(214,212,st.message,1,muted);
  if(st.state==MSA_WAITING){txt(214,254,"ACESSE:",1,white);txt(214,276,st.verification_uri,1,cyan);txt(214,310,"DIGITE O CODIGO:",1,white);txt(214,335,st.user_code,3,cyan);txt(214,385,"Y: CANCELAR",1,muted);}
  else if(st.state==MSA_AUTHENTICATED){txt(214,250,"XBOX LIVE: OK",2,cyan);txt(214,290,"HASH DE USUARIO RECEBIDO",1,white);}
  else if(st.state==MSA_FAILED){txt(214,250,st.error,1,(SDL_Color){245,120,120,255});txt(214,300,"A: TENTAR NOVAMENTE",1,cyan);}
  else if(st.state==MSA_IDLE||st.state==MSA_CANCELLED){txt(214,280,"A: INICIAR LOGIN",2,cyan);}
 } else {rect(194,125,425,230,(SDL_Color){20,31,49,255});txt(214,155,"MODULO EM PREPARACAO",2,cyan);txt(214,198,"ESTA BUILD VALIDA A INTERFACE",1,white);txt(214,224,"E O AMBIENTE ARM64.",1,white);txt(214,278,"NAO INCLUI JOGOS OU BIOS.",1,muted);}
 txt(20,466,"A: SELECIONAR    DIRECIONAL: NAVEGAR    START: HOME",1,muted);
 SDL_RenderPresent(ren);
 if(render_frames<3)orbita_log("FRAME","SDL_RenderPresent called frame=%llu page=%d",(unsigned long long)render_frames,page);
 render_frames++;
}
int main(int argc,char**argv){(void)argc;(void)argv;orbita_log_init();SDL_LogSetAllPriority(SDL_LOG_PRIORITY_INFO);orbita_log("SDL","SDL_Init starting");
 if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0){orbita_log("FATAL","SDL_Init failed: %s",SDL_GetError());orbita_log_close();return 2;}
 orbita_log("SDL","SDL_Init OK video_driver=%s",SDL_GetCurrentVideoDriver()?SDL_GetCurrentVideoDriver():"(none)");
 if(SDL_InitSubSystem(SDL_INIT_AUDIO)==0){
  SDL_AudioSpec want={0}, have={0};want.freq=48000;want.format=AUDIO_S16SYS;want.channels=2;want.samples=1024;
  audio_device=SDL_OpenAudioDevice(NULL,0,&want,&have,0);
  if(audio_device){audio_ready=1;SDL_PauseAudioDevice(audio_device,1);orbita_log("AUDIO","opened freq=%d channels=%d format=0x%x",have.freq,have.channels,have.format);}
  else orbita_log("WARN","SDL audio device unavailable: %s",SDL_GetError());
 }else orbita_log("WARN","SDL audio subsystem unavailable: %s",SDL_GetError());
 SDL_StartTextInput();SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");
 SDL_Window*w=SDL_CreateWindow("ORBITA R36S - BUILD 0.6",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,W,H,SDL_WINDOW_FULLSCREEN);
 if(!w){orbita_log("WARN","fullscreen window failed: %s",SDL_GetError());w=SDL_CreateWindow("ORBITA R36S - BUILD 0.6",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,W,H,0);}
 if(!w){orbita_log("FATAL","window creation failed: %s",SDL_GetError());SDL_Quit();orbita_log_close();return 3;}
 orbita_log("SDL","window created");
 ren=SDL_CreateRenderer(w,-1,SDL_RENDERER_ACCELERATED|SDL_RENDERER_PRESENTVSYNC);
 if(ren)orbita_log("RENDER","accelerated+vsync renderer selected");
 if(!ren){orbita_log("WARN","accelerated+vsync renderer failed: %s",SDL_GetError());ren=SDL_CreateRenderer(w,-1,SDL_RENDERER_ACCELERATED);if(ren)orbita_log("RENDER","accelerated renderer selected without vsync");}
 if(!ren){orbita_log("WARN","accelerated renderer failed: %s",SDL_GetError());ren=SDL_CreateRenderer(w,-1,SDL_RENDERER_SOFTWARE);if(ren)orbita_log("RENDER","software renderer fallback selected");}
 if(!ren){orbita_log("FATAL","all SDL renderers failed: %s",SDL_GetError());SDL_DestroyWindow(w);SDL_Quit();orbita_log_close();return 4;}
 orbita_log_sdl_renderer(w,ren);
 int joys=SDL_NumJoysticks();orbita_log("INPUT","SDL_NumJoysticks=%d",joys);
 for(int i=0;i<SDL_NumJoysticks();i++)if(SDL_IsGameController(i)&&SDL_GameControllerOpen(i))controller_count++;
 core_status=orbita_core_probe();orbita_log("CORE","orbita_core_probe=%s",core_status==0?"PASS":"FAIL");int cat=oc_init();orbita_log("CATALOG","oc_init=%d",cat);oc_refresh_async();int running=1;SDL_Event e;draw();orbita_log("FRAME","initial draw completed");while(running){if(SDL_WaitEventTimeout(&e,250)){if(e.type==SDL_QUIT){running=0;break;}if(e.type==SDL_KEYDOWN){switch(e.key.keysym.sym){case SDLK_ESCAPE:page=0;selected=0;catalog_cursor=0;break;case SDLK_BACKSPACE:if(page==1&&catalog_query[0])catalog_query[strlen(catalog_query)-1]=0;else {page=0;selected=0;}catalog_cursor=0;break;case SDLK_UP:if(page==1||page==2||page==7){if(catalog_cursor>0)catalog_cursor--;}else selected=(selected+7)%8;break;case SDLK_DOWN:if(page==1||page==2||page==7){if(catalog_cursor+1<catalog_items(page))catalog_cursor++;}else selected=(selected+1)%8;break;case SDLK_RETURN:case SDLK_SPACE:if(page==1||page==2||page==7){oc_game_t g;if(catalog_item(page,catalog_cursor,&g))oc_touch_recent(g.product);}else{page=selected;catalog_cursor=0;}if(page==6){msa_status_t st;msa_auth_get_status(&st);if(st.state==MSA_IDLE||st.state==MSA_FAILED||st.state==MSA_CANCELLED)msa_auth_start();}break;case SDLK_HOME:page=0;selected=0;break;case SDLK_x:if(page==1||page==2||page==7){oc_game_t g;if(catalog_item(page,catalog_cursor,&g))oc_toggle_favorite(g.product);}break;case SDLK_y:if(page==1||page==2||page==7)oc_refresh_async();break;default:break;}draw();}
 if(e.type==SDL_TEXTINPUT&&page==1){size_t qn=strlen(catalog_query),add=strlen(e.text.text);if(qn+add<sizeof(catalog_query)-1)strncat(catalog_query,e.text.text,sizeof(catalog_query)-qn-1);catalog_cursor=0;draw();}
 if(e.type==SDL_CONTROLLERBUTTONDOWN){
  const char *logical=SDL_GameControllerGetStringForButton((SDL_GameControllerButton)e.cbutton.button);
  snprintf(last_input_event,sizeof(last_input_event),"SDL: %.66s",logical?logical:"UNKNOWN");
  orbita_log("INPUT","logical button=%s index=%u device=%d",logical?logical:"UNKNOWN",(unsigned)e.cbutton.button,e.cbutton.which);
 if(page==1&&search_mode){
  switch(e.cbutton.button){
   case SDL_CONTROLLER_BUTTON_DPAD_UP:search_key_cursor=(search_key_cursor+24)%32;break;
   case SDL_CONTROLLER_BUTTON_DPAD_DOWN:search_key_cursor=(search_key_cursor+8)%32;break;
   case SDL_CONTROLLER_BUTTON_DPAD_LEFT:search_key_cursor=(search_key_cursor+31)%32;break;
   case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:search_key_cursor=(search_key_cursor+1)%32;break;
   case SDL_CONTROLLER_BUTTON_A:
    if(search_key_cursor<26){size_t n=strlen(catalog_query);if(n<sizeof(catalog_query)-1){catalog_query[n]=(char)('A'+search_key_cursor);catalog_query[n+1]=0;}}
    else if(search_key_cursor==26){size_t n=strlen(catalog_query);if(n<sizeof(catalog_query)-1){catalog_query[n]=' ';catalog_query[n+1]=0;}}
    else if(search_key_cursor==27){size_t n=strlen(catalog_query);if(n)catalog_query[n-1]=0;}
    else if(search_key_cursor==28){catalog_query[0]=0;}
    else if(search_key_cursor==29)search_mode=0;
    catalog_cursor=0;break;
   case SDL_CONTROLLER_BUTTON_B:search_mode=0;break;
   default:break;
  }
 }else{
  switch(e.cbutton.button){
   case SDL_CONTROLLER_BUTTON_DPAD_UP:if(page==1||page==2||page==7){if(catalog_cursor>0)catalog_cursor--;}else selected=(selected+7)%8;break;
   case SDL_CONTROLLER_BUTTON_DPAD_DOWN:if(page==1||page==2||page==7){if(catalog_cursor+1<catalog_items(page))catalog_cursor++;}else selected=(selected+1)%8;break;
   case SDL_CONTROLLER_BUTTON_A:if(page==1||page==2||page==7){oc_game_t g;if(catalog_item(page,catalog_cursor,&g))oc_touch_recent(g.product);}else {page=selected;catalog_cursor=0;}if(page==6){msa_status_t st;msa_auth_get_status(&st);if(st.state==MSA_IDLE||st.state==MSA_FAILED||st.state==MSA_CANCELLED)msa_auth_start();}break;
   case SDL_CONTROLLER_BUTTON_B:if(page==6)msa_auth_cancel();page=0;selected=0;catalog_cursor=0;break;
   case SDL_CONTROLLER_BUTTON_Y:if(page==1||page==2||page==7)oc_refresh_async();else msa_auth_cancel();break;
   case SDL_CONTROLLER_BUTTON_X:if(page==1||page==2||page==7){oc_game_t g;if(catalog_item(page,catalog_cursor,&g))oc_toggle_favorite(g.product);}break;
   case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:if(page==1){search_mode=1;search_key_cursor=0;}break;
   case SDL_CONTROLLER_BUTTON_START:page=0;selected=0;break;
   default:break;
  }
 }
 draw();}
 if(e.type==SDL_CONTROLLERAXISMOTION){if(e.caxis.axis<SDL_CONTROLLER_AXIS_MAX)axes[e.caxis.axis]=e.caxis.value;orbita_log("INPUT","logical axis=%u value=%d device=%d",(unsigned)e.caxis.axis,(int)e.caxis.value,e.caxis.which);if(page==4)draw();}
 if(e.type==SDL_JOYBUTTONDOWN){snprintf(last_input_event,sizeof(last_input_event),"RAW BUTTON %u",(unsigned)e.jbutton.button);orbita_log("INPUT_RAW","joystick button=%u device=%d",(unsigned)e.jbutton.button,e.jbutton.which);if(page==4)draw();}
 if(e.type==SDL_JOYHATMOTION){snprintf(last_input_event,sizeof(last_input_event),"RAW HAT %u VALUE %u",(unsigned)e.jhat.hat,(unsigned)e.jhat.value);orbita_log("INPUT_RAW","joystick hat=%u value=%u device=%d",(unsigned)e.jhat.hat,(unsigned)e.jhat.value,e.jhat.which);if(page==4)draw();}
 if(e.type==SDL_CONTROLLERDEVICEADDED){SDL_GameController *gc=SDL_GameControllerOpen(e.cdevice.which);if(gc)controller_count++;if(page==4)draw();}
 if(e.type==SDL_CONTROLLERDEVICEREMOVED){if(controller_count>0)controller_count--;memset(axes,0,sizeof(axes));if(page==4)draw();}
 if(e.type==SDL_WINDOWEVENT&&e.window.event==SDL_WINDOWEVENT_EXPOSED)draw();
 if(e.type==SDL_QUIT){running=0;break;}
 } oc_poll();if(page==6||page==1||page==2||page==7)draw(); }
 orbita_log("SHUTDOWN","begin cleanup");oc_shutdown();if(catalog_texture)SDL_DestroyTexture(catalog_texture);msa_auth_shutdown();if(audio_device)SDL_CloseAudioDevice(audio_device);SDL_QuitSubSystem(SDL_INIT_AUDIO);SDL_StopTextInput();SDL_DestroyRenderer(ren);SDL_DestroyWindow(w);SDL_Quit();orbita_log("SHUTDOWN","clean exit frames=%llu",(unsigned long long)render_frames);orbita_log_close();return 0;}
