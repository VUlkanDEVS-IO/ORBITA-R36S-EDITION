#define _POSIX_C_SOURCE 200809L
#include "orbita_xui.h"
#include "original/xui.h"
#include "../auth/msa_auth.h"
#include "../catalog/catalog.h"
#include "stb_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XW 960
#define XH 720
#define ROW_LIMIT 120
#define ROW_COUNT 5
#define COVER_CACHE 48

typedef struct {
    char id[24];
    uint32_t *pixels;
    xui_image_t image;
    unsigned long age;
} cover_slot_t;

static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static SDL_Texture *g_video_texture;
static int g_video_active;
static void (*g_play_callback)(void *,const char *);
static void (*g_stop_callback)(void *);
static void *g_stream_user;
static uint32_t *g_pixels;
static xui_canvas_t g_canvas;
static xui_view_t *g_view;
static xui_home_data_t g_home;
static xui_status_t g_status;
static xui_row_t g_rows[ROW_COUNT];
static xui_item_t g_items[ROW_COUNT][ROW_LIMIT];
static oc_game_t g_games[ROW_COUNT][ROW_LIMIT];
static int g_row_map[ROW_COUNT];
static int g_row_count[ROW_COUNT];
static cover_slot_t g_covers[COVER_CACHE];
static char g_hero_id[24];
static uint32_t *g_hero_pixels;
static xui_image_t g_hero_image;
static unsigned long g_age;
static int g_focus_row;
static int g_focus_col;
static int g_initialized;
static int g_was_authenticated;
static int g_last_busy;
static int g_catalog_generation;
static char g_notice[160];

enum { ROW_RECENT=0, ROW_POPULAR=1, ROW_NEW=2, ROW_ALL=3, ROW_FAVORITES=4 };

static void free_cover(cover_slot_t *s) {
    if (!s) return;
    free(s->pixels);
    memset(s, 0, sizeof(*s));
}
static int decode_jpeg(const unsigned char *jpg, size_t n, uint32_t **out,
                       int *out_w, int *out_h) {
    int w=0,h=0,channels=0;
    if (!jpg || n==0 || n>(size_t)0x7fffffff) return -1;
    unsigned char *rgb=stbi_load_from_memory(jpg,(int)n,&w,&h,&channels,3);
    if (!rgb || w<=0 || h<=0 || (size_t)w*(size_t)h>16u*1024u*1024u) {
        if (rgb) stbi_image_free(rgb);
        return -1;
    }
    uint32_t *px=(uint32_t*)malloc((size_t)w*(size_t)h*sizeof(uint32_t));
    if (!px) { stbi_image_free(rgb); return -1; }
    for (size_t i=0;i<(size_t)w*(size_t)h;i++)
        px[i]=((uint32_t)rgb[i*3]<<16)|((uint32_t)rgb[i*3+1]<<8)|rgb[i*3+2];
    stbi_image_free(rgb);
    *out=px;*out_w=w;*out_h=h;
    return 0;
}
static cover_slot_t *cover_slot(const char *id) {
    if (!id || !*id) return NULL;
    for (int i=0;i<COVER_CACHE;i++) {
        if (g_covers[i].pixels && strcmp(g_covers[i].id,id)==0) {
            g_covers[i].age=++g_age;
            return &g_covers[i];
        }
    }
    int victim=0;
    for (int i=0;i<COVER_CACHE;i++) {
        if (!g_covers[i].pixels) { victim=i; break; }
        if (g_covers[i].age<g_covers[victim].age) victim=i;
    }
    cover_slot_t *s=&g_covers[victim];
    free_cover(s);
    unsigned char *jpg=NULL;size_t n=0;
    if (oc_cover_read(id,&jpg,&n)!=0) return NULL;
    int w=0,h=0;uint32_t *px=NULL;
    int rc=decode_jpeg(jpg,n,&px,&w,&h);free(jpg);
    if (rc!=0) return NULL;
    snprintf(s->id,sizeof(s->id),"%s",id);
    s->pixels=px;s->image.px=px;s->image.w=w;s->image.h=h;s->image.stride=w;s->image.fmt=XUI_FMT_XRGB;
    s->age=++g_age;
    return s;
}
static const xui_image_t *get_cover(void *unused,const char *id) {
    (void)unused;cover_slot_t *s=cover_slot(id);return s?&s->image:NULL;
}
static const xui_image_t *get_hero(void *unused,const char *id) {
    (void)unused;
    if (!id || !*id) return NULL;
    if (g_hero_pixels && strcmp(g_hero_id,id)==0) return &g_hero_image;
    free(g_hero_pixels);g_hero_pixels=NULL;g_hero_id[0]=0;
    unsigned char *jpg=NULL;size_t n=0;
    if (oc_hero_read(id,&jpg,&n)!=0) return NULL;
    int w=0,h=0;uint32_t *px=NULL;
    int rc=decode_jpeg(jpg,n,&px,&w,&h);free(jpg);
    if (rc!=0) return NULL;
    g_hero_pixels=px;
    snprintf(g_hero_id,sizeof(g_hero_id),"%s",id);
    g_hero_image.px=px;g_hero_image.w=w;g_hero_image.h=h;g_hero_image.stride=w;g_hero_image.fmt=XUI_FMT_XRGB;
    return &g_hero_image;
}
static int row_fetch(int row,int index,oc_game_t *out) {
    switch(row) {
        case ROW_RECENT: return oc_get_recent(index,out);
        case ROW_POPULAR: return oc_get_popular(index,out);
        case ROW_NEW: return oc_get_new(index,out);
        case ROW_FAVORITES: return oc_get_favorite(index,out);
        default: return oc_get(index,out);
    }
}
static int row_items_count(int row) {
    switch(row) {
        case ROW_RECENT: return oc_count_recent();
        case ROW_POPULAR: return oc_count_popular();
        case ROW_NEW: return oc_count_new();
        case ROW_FAVORITES: return oc_count_favorites();
        default: return oc_count();
    }
}
static void rebuild_rows(void) {
    static const char *titles[ROW_COUNT]={
        "Voltar a jogar","Mais populares na nuvem",
        "Adicionados recentemente","Todos os jogos","Favoritos"
    };
    int maps[ROW_COUNT]={ROW_RECENT,ROW_POPULAR,ROW_NEW,ROW_ALL,ROW_FAVORITES};
    int used=0;
    for(int k=0;k<ROW_COUNT;k++) {
        int source=maps[k],n=row_items_count(source);
        if(n>ROW_LIMIT)n=ROW_LIMIT;
        if(n<=0 && source!=ROW_ALL) continue;
        g_row_map[used]=source;g_row_count[used]=n;
        for(int i=0;i<n;i++) {
            oc_game_t *g=&g_games[used][i];
            if(!row_fetch(source,i,g)) { n=i;break; }
            g_items[used][i].id=g->product;
            g_items[used][i].name=g->name;
            g_items[used][i].flags=0;
            g_items[used][i].game=i;
        }
        g_row_count[used]=n;
        g_rows[used].title=titles[k];
        g_rows[used].items=g_items[used];
        g_rows[used].n=n;
        used++;
    }
    g_home.rows=g_rows;
    g_home.nrows=used;
    if(g_home.nrows<1)g_home.nrows=1;
    if(g_focus_row>=g_home.nrows)g_focus_row=g_home.nrows-1;
    if(g_focus_row<0)g_focus_row=0;
    if(g_focus_col>=g_rows[g_focus_row].n)g_focus_col=g_rows[g_focus_row].n>0?g_rows[g_focus_row].n-1:0;
    if(g_focus_col<0)g_focus_col=0;
    g_home.row=g_focus_row;g_home.col=g_focus_col;
    g_home.rows_gen++;
    g_home.img_gen++;
    g_catalog_generation++;
    xui_view_invalidate(g_view);
}
static int current_game(oc_game_t *out) {
    if(!out||g_focus_row<0||g_focus_row>=g_home.nrows)return 0;
    if(g_focus_col<0||g_focus_col>=g_row_count[g_focus_row])return 0;
    return row_fetch(g_row_map[g_focus_row],g_focus_col,out);
}
static void auth_screen(const msa_status_t *a) {
    memset(&g_status,0,sizeof(g_status));
    g_status.progress=-1;
    g_status.qr_payload=NULL;
    if(a->state==MSA_WAITING) {
        g_status.kind=XUI_ST_LOGIN;
        g_status.title="Entre na sua conta Microsoft";
        g_status.text="Escaneie o QR ou use o celular/computador para entrar.";
        g_status.url=a->verification_uri;
        g_status.qr_payload=a->verification_uri;
        g_status.code=a->user_code;
        g_status.detail=a->message[0]?a->message:"O código expira automaticamente.";
        g_status.hint="Y:Cancelar";
    } else if(a->state==MSA_FAILED || a->state==MSA_CANCELLED) {
        g_status.kind=XUI_ST_ERROR;
        g_status.title=a->state==MSA_CANCELLED?"Login cancelado":"Não foi possível entrar";
        g_status.text=a->error[0]?a->error:"Verifique a internet e tente novamente.";
        g_status.detail=a->message;
        g_status.hint="A:Tentar novamente";
    } else {
        g_status.kind=XUI_ST_LOADING;
        g_status.title="Conectando à Microsoft";
        g_status.text="Preparando a autenticação segura da sua conta.";
        g_status.detail=a->message[0]?a->message:"Aguarde a geração do código de acesso.";
        g_status.hint="Y:Cancelar";
    }
}
int orbita_xui_init(SDL_Renderer *renderer) {
    if(g_initialized)return 0;
    if(!renderer)return -1;
    g_renderer=renderer;
    g_pixels=(uint32_t*)calloc((size_t)XW*(size_t)XH,sizeof(uint32_t));
    if(!g_pixels)return -1;
    xui_canvas_init(&g_canvas,g_pixels,XW,XH,XW);
    g_view=xui_view_new(XW,XH);
    if(!g_view){free(g_pixels);g_pixels=NULL;return -1;}
    g_texture=SDL_CreateTexture(g_renderer,SDL_PIXELFORMAT_RGB888,
                                SDL_TEXTUREACCESS_STREAMING,XW,XH);
    if(!g_texture) {
        SDL_DestroyTexture(g_texture);g_texture=NULL;
    SDL_DestroyTexture(g_video_texture);g_video_texture=NULL;g_video_active=0;
        xui_view_free(g_view);g_view=NULL;free(g_pixels);g_pixels=NULL;
        return -1;
    }
    SDL_SetTextureBlendMode(g_texture,SDL_BLENDMODE_NONE);
    memset(&g_home,0,sizeof(g_home));
    g_home.version="v0.8";
    g_home.hint="A:Detalhes|X:Favorito|Y:Atualizar";
    g_home.cover=get_cover;g_home.hero=get_hero;
    g_home.row=0;g_home.col=0;g_home.nrows=0;
    g_home.net_kind=0;
    g_initialized=1;
    rebuild_rows();
    g_last_busy=oc_busy();
    return 0;
}
void orbita_xui_shutdown(void) {
    if(!g_initialized)return;
    for(int i=0;i<COVER_CACHE;i++)free_cover(&g_covers[i]);
    free(g_hero_pixels);g_hero_pixels=NULL;
    xui_view_free(g_view);g_view=NULL;
    SDL_DestroyTexture(g_texture);g_texture=NULL;
    free(g_pixels);g_pixels=NULL;
    g_renderer=NULL;g_initialized=0;
}
void orbita_xui_draw(unsigned now_ms) {
    if(!g_initialized)return;
    if(g_video_active && g_video_texture) {
        SDL_SetRenderDrawColor(g_renderer,0,0,0,255);
        SDL_RenderClear(g_renderer);
        SDL_Rect dst={0,60,640,360};
        SDL_RenderCopy(g_renderer,g_video_texture,NULL,&dst);
        SDL_RenderPresent(g_renderer);
        return;
    }
    msa_status_t a;msa_auth_get_status(&a);
    int authenticated=a.state==MSA_AUTHENTICATED;
    int busy=oc_busy();
    if(authenticated && !g_was_authenticated) {
        g_was_authenticated=1;
        rebuild_rows();
        xui_view_invalidate(g_view);
    } else if(!authenticated && g_was_authenticated) {
        g_was_authenticated=0;
        xui_view_invalidate(g_view);
    }
    if(authenticated && (busy!=g_last_busy || g_catalog_generation==0)) {
        if(g_last_busy && !busy) {
            for(int i=0;i<COVER_CACHE;i++)free_cover(&g_covers[i]);
            free(g_hero_pixels);g_hero_pixels=NULL;g_hero_id[0]=0;
        }
        rebuild_rows();
    }
    g_last_busy=busy;
    xui_rect_t dirty;
    if(authenticated) {
        g_home.row=g_focus_row;g_home.col=g_focus_col;
        g_home.notice=g_notice[0]?g_notice:(busy?oc_message():NULL);
        int anim=0;dirty=xui_home_frame(g_view,&g_canvas,&g_home,NULL,now_ms,&anim);
    } else {
        auth_screen(&a);
        int anim=0;dirty=xui_status_frame(g_view,&g_canvas,&g_status,&g_home,now_ms,&anim);
    }
    if(dirty.w>0 && dirty.h>0) {
        SDL_Rect r={dirty.x,dirty.y,dirty.w,dirty.h};
        SDL_UpdateTexture(g_texture,&r,g_pixels+(size_t)dirty.y*XW+dirty.x,XW*(int)sizeof(uint32_t));
    }
    SDL_RenderClear(g_renderer);
    SDL_Rect dst={0,0,640,480};
    SDL_RenderCopy(g_renderer,g_texture,NULL,&dst);
    SDL_RenderPresent(g_renderer);
}
static void show_notice(const char *s) {
    snprintf(g_notice,sizeof(g_notice),"%s",s?s:"");
}
void orbita_xui_set_stream_callbacks(void (*play)(void *,const char *),void (*stop)(void *),void *user) {
    g_play_callback=play;g_stop_callback=stop;g_stream_user=user;
}
void orbita_xui_video_frame(const uint8_t *y,const uint8_t *u,const uint8_t *v) {
    if(!g_initialized||!y||!u||!v)return;
    if(!g_video_texture)g_video_texture=SDL_CreateTexture(g_renderer,SDL_PIXELFORMAT_IYUV,
        SDL_TEXTUREACCESS_STREAMING,640,360);
    if(!g_video_texture)return;
    if(SDL_UpdateYUVTexture(g_video_texture,NULL,y,640,u,320,v,320)==0)g_video_active=1;
}
void orbita_xui_video_stop(void) { g_video_active=0; }
void orbita_xui_button(SDL_GameControllerButton button) {
    msa_status_t a;msa_auth_get_status(&a);
    if(a.state!=MSA_AUTHENTICATED) {
        if(button==SDL_CONTROLLER_BUTTON_A &&
           (a.state==MSA_FAILED || a.state==MSA_CANCELLED)) msa_auth_start();
        else if(button==SDL_CONTROLLER_BUTTON_Y) msa_auth_cancel();
        return;
    }
    int changed=0;
    switch(button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            if(g_focus_row>0){g_focus_row--;g_focus_col=0;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            if(g_focus_row+1<g_home.nrows){g_focus_row++;g_focus_col=0;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            if(g_focus_col>0){g_focus_col--;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            if(g_focus_row<g_home.nrows && g_focus_col+1<g_row_count[g_focus_row]){g_focus_col++;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_A: {
            oc_game_t game;
            if(current_game(&game)) {
                oc_touch_recent(game.product);
                if(g_play_callback)g_play_callback(g_stream_user,game.product);
                else show_notice("Inicialização de Cloud Gaming indisponível.");
                rebuild_rows();
            }
            break;
        }
        case SDL_CONTROLLER_BUTTON_X: {
            oc_game_t game;
            if(current_game(&game)){oc_toggle_favorite(game.product);rebuild_rows();}
            break;
        }
        case SDL_CONTROLLER_BUTTON_Y:
            oc_refresh_async();show_notice("Atualizando catálogo e artes...");
            break;
        case SDL_CONTROLLER_BUTTON_B:
            if(g_stop_callback)g_stop_callback(g_stream_user);
            orbita_xui_video_stop();
            show_notice("ORBITA R36S");
            break;
        default:break;
    }
    if(changed){g_home.row=g_focus_row;g_home.col=g_focus_col;show_notice("");}
}
void orbita_xui_key(SDL_Keycode key) {
    switch(key) {
        case SDLK_UP:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_UP);break;
        case SDLK_DOWN:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);break;
        case SDLK_LEFT:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);break;
        case SDLK_RIGHT:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);break;
        case SDLK_RETURN:case SDLK_SPACE:orbita_xui_button(SDL_CONTROLLER_BUTTON_A);break;
        case SDLK_x:orbita_xui_button(SDL_CONTROLLER_BUTTON_X);break;
        case SDLK_y:orbita_xui_button(SDL_CONTROLLER_BUTTON_Y);break;
        case SDLK_ESCAPE:orbita_xui_button(SDL_CONTROLLER_BUTTON_B);break;
        default:break;
    }
}
