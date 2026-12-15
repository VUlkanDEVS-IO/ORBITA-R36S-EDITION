#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "orbita_xui.h"
#include "original/xui.h"
#include "../auth/msa_auth.h"
#include "../catalog/catalog.h"
#include "../xbox/xbox_services.h"
#include "../session/cloud_stream.h"
#include "../audio/audio_output.h"
#include "xc_port.h"
#include "stb_image.h"
#include "qrcodegen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <strings.h>

static int orbita_detect_net_kind(void) {
    struct ifaddrs *items=NULL;
    int kind=0;
    if(getifaddrs(&items)!=0)return 0;
    for(struct ifaddrs *it=items;it;it=it->ifa_next) {
        if(!it->ifa_name||!it->ifa_addr||it->ifa_addr->sa_family!=AF_INET)continue;
        if(!(it->ifa_flags&IFF_UP)||(it->ifa_flags&IFF_LOOPBACK))continue;
        if(!strncmp(it->ifa_name,"wl",2))kind=2;
        else if(kind==0&&(!strncmp(it->ifa_name,"eth",3)||!strncmp(it->ifa_name,"en",2)))kind=1;
    }
    freeifaddrs(items);
    return kind;
}

#define XW 960
#define XH 720
#define ROW_LIMIT 120
#define ROW_COUNT 3
#define COVER_CACHE 16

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
static void hub_draw_game_badges(int x,int y,const oc_game_t *game);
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
#define XBOX_AVATAR_CACHE 9
typedef struct {
    char id[24];
    uint32_t large[64*64];
    uint32_t small[32*32];
    xui_image_t large_image;
    xui_image_t small_image;
    unsigned long age;
} xbox_avatar_slot_t;
static xbox_avatar_slot_t g_xbox_avatars[XBOX_AVATAR_CACHE];
static unsigned long g_xbox_avatar_age;
static char g_hero_id[24];
static uint32_t *g_hero_pixels;
/* These two resources are also released by shutdown(), before the hub-page
   implementation section where the rest of the detail-screen state lives. */
static uint32_t *g_detail_pixels;
static int g_detail_loaded_slide=-1;
static xui_image_t g_hero_image;
static unsigned long g_age;
static int g_focus_row;
static int g_focus_col;
static int g_initialized;
static int g_was_authenticated;

static int g_catalog_generation;
static unsigned g_seen_catalog_generation;
static unsigned g_xbox_generation;
static char g_notice[160];
static int g_bottom_nav_active;
static int g_bottom_nav_focus;
static int g_settings_focus=9;
static unsigned char g_stream_bitrate_index=1; /* 600/900/1200 kbps */
static unsigned char g_stream_fps_index=1; /* 24/30 fps */
static int g_store_category;
static int g_store_index;
static unsigned char g_theme_index;
static unsigned char g_language_index;
static unsigned char g_menu_sounds_enabled=1;
static orbita_audio_output *g_ui_audio;
static const char *const g_theme_names[]={"ORBITA SKY","XBOX GREEN","PURPLE","MINECRAFT"};
static uint32_t ui_accent(void) {
    static const uint32_t colors[]={
        XUI_RGB(56,182,255), XUI_RGB(16,124,16), XUI_RGB(160,104,220), XUI_RGB(126,200,92)
    };
    return colors[g_theme_index<4?g_theme_index:0];
}
/* Keep the Minecraft preset visually distinct without expensive textures. */
#undef XUI_C_BG
#undef XUI_C_PANEL
#undef XUI_C_BUTTON
#define XUI_C_BG (g_theme_index==3?XUI_RGB(18,34,25):XUI_RGB(27,28,30))
#define XUI_C_PANEL (g_theme_index==3?XUI_RGB(39,59,42):XUI_RGB(45,48,53))
#define XUI_C_BUTTON (g_theme_index==3?XUI_RGB(65,83,49):XUI_RGB(59,62,68))

typedef struct { const char *pt; const char *en; } ui_translation_t;
static const ui_translation_t ui_translations[] = {
 {"Destaques","Featured"},{"Populares na nuvem","Popular on Cloud"},{"Adicionados recentemente","Recently added"},
 {"Detalhes do jogo","Game details"},{"Nenhum título selecionado.","No game selected."},
 {"Sinopse, arte oficial e capturas do jogo.","Synopsis, official artwork and game screenshots."},
 {"ARTE OFICIAL","OFFICIAL ARTWORK"},{"Imagens do jogo ainda indisponíveis","Game images are not available yet"},
 {"SINOPSE","SYNOPSIS"},{"A Microsoft não forneceu uma sinopse para este título no catálogo regional.","Microsoft did not provide a synopsis for this title in the regional catalog."},
 {"B: jogar agora   A: voltar   L/R: trocar imagens","B: Play now   A: Back   L/R: Change images"},
 {"B: obter na Store   A: voltar   L/R: trocar imagens","B: Get from Store   A: Back   L/R: Change images"},
 {"B: jogar/obter   A: voltar   L/R: trocar imagens","B: Play/Get   A: Back   L/R: Change images"},
 {"B: perfil   A: voltar   X: atualizar","B: Profile   A: Back   X: Refresh"},
 {"B: salvar   A: voltar   Direcional: ajustar","B: Save   A: Back   D-pad: Adjust"},
 {"B: atualizar catalogo   A: voltar   Direcional: navegar","B: Refresh catalog   A: Back   D-pad: Navigate"},
 {"A: voltar   |   START: menu","A: Back   |   START: Menu"},
 {"A: voltar aos detalhes do jogo","A: Back to game details"},
 {"B: abrir ficha do catalogo","B: Open catalog page"},
 {"Ficha ainda nao retornada pelo catalogo local.","The local catalog has not returned this game yet."},
 {"Nenhum jogo nesta secao","No games in this section"},
 {"Atualizando catalogo...","Refreshing catalog..."},
 {"B: tentar novamente   A: detalhes","B: Retry   A: Details"},
 {"A sessão será exibida aqui quando o vídeo chegar.","The session will appear here when video arrives."},
 {"A: voltar   |   START: menu","A: Back   |   START: Menu"},
 {"Idioma / Language","Language"},{"Sons de navegacao","Menu sounds"},{"LIGADOS","ON"},{"DESLIGADOS","OFF"},
 {"Português (Brasil)","Portuguese (Brazil)"},{"DESEMPENHO 480x270 / 600 kbps","PERFORMANCE 480x270 / 600 kbps"},
 {"EQUILIBRADO 640x360 / 900 kbps","BALANCED 640x360 / 900 kbps"},{"NITIDEZ 854x480 / 1300 kbps","SHARP 854x480 / 1300 kbps"},
 {"Perfil: 480x270 / 640x360 / 854x480. 30 FPS. Aplicado no proximo jogo.","Profiles: 480x270 / 640x360 / 854x480. 30 FPS. Applied to the next game."},
 {"Perfil grafico: 30 FPS. Idioma e sons salvos automaticamente.","Graphics: 30 FPS. Language and sound settings are saved automatically."},
 {"ORBITA SKY","ORBITA SKY"},{"XBOX GREEN","XBOX GREEN"},{"PURPLE","PURPLE"},{"MINECRAFT","MINECRAFT"},
 {"Entre na sua conta Microsoft","Sign in to your Microsoft account"},{"Escaneie o QR ou use o celular/computador para entrar.","Scan the QR code or use your phone/computer to sign in."},
 {"O código expira automaticamente.","The code expires automatically."},{"Y:Cancelar","Y:Cancel"},{"Login cancelado","Sign-in cancelled"},
 {"Não foi possível entrar","Could not sign in"},{"Verifique a internet e tente novamente.","Check your internet connection and try again."},
 {"B:Tentar novamente","B:Try again"},{"Conectando à Microsoft","Connecting to Microsoft"},{"Preparando a autenticação segura da sua conta.","Preparing secure account authentication."},
 {"Aguarde a geração do código de acesso.","Waiting for the sign-in code."},
 {"Pesquisar jogos","Search games"},{"Catalogo Cloud","Cloud catalog"},{"Perfil Microsoft","Microsoft profile"},{"Amigos Xbox","Xbox friends"},
 {"XP e conquistas","XP & achievements"},{"Personalizacao","Personalization"},{"Favoritos","Favorites"},{"Recentes","Recent"},
 {"Meus Jogos","My Games"},{"Catálogo Xbox","Xbox catalog"},{"Novidades","What's New"},{"Rewards","Rewards"},{"Suporte","Support"},
 {"Painel principal","Dashboard"},{"Biblioteca, conta Xbox e catalogo Cloud.","Library, Xbox account and Cloud catalog."},
 {"B: Abrir   A: Voltar   Direcional: navegar","B: Open   A: Back   D-pad: Navigate"},
 {"ESPACO","SPACE"},{"APAGAR","DELETE"},{"LIMPAR","CLEAR"},{"BUSCAR","SEARCH"},
 {"Digite o nome do jogo...","Enter a game name..."},{"Resultados selecionados","Selected results"},
 {"Nenhum jogo encontrado. Limpe a busca ou atualize o catalogo.","No games found. Clear the search or refresh the catalog."},
 {"Esq/Dir: selecionar  B: detalhes  A: menu","Left/Right: Select  B: Details  A: Menu"},
 {"Direcional: escolher  B: digitar  Y: resultados","D-pad: Choose  B: Type  Y: Results"},
 {"Dados reais da conta Xbox autenticada.","Real data from the signed-in Xbox account."},
 {"Conta Microsoft desconectada","Microsoft account disconnected"},{"Consultando perfil Xbox...","Loading Xbox profile..."},
 {"A consulta roda em segundo plano; a interface continua navegavel.","This runs in the background; the interface remains responsive."},
 {"Perfil Xbox indisponivel","Xbox profile unavailable"},{"O servico nao retornou os dados do perfil.","The service did not return profile data."},
 {"GAMERTAG","GAMERTAG"},{"NOME DE EXIBICAO","DISPLAY NAME"},{"GAMERSCORE","GAMERSCORE"},{"Nao informado","Not provided"},
 {"Carregando pessoas Xbox...","Loading Xbox people..."},{"Lista de amigos indisponivel","Friends list unavailable"},
 {"A Microsoft nao retornou a lista de pessoas.","Microsoft did not return a people list."},{"Nenhum amigo retornado","No friends returned"},
 {"Sua presenca propria continua sendo consultada independentemente da lista.","Your own presence is checked independently of the friends list."},
 {"Indisponivel","Unavailable"},{"online","online"},{"Convites pelo overlay oficial Xbox durante o streaming. X: atualizar","Invites use the official Xbox overlay during streaming. X: Refresh"},
 {"Presenca indisponivel; privacidade da conta pode ocultar o status.","Presence unavailable; account privacy may hide status."},
 {"Consultando conquistas...","Loading achievements..."},{"Conquistas indisponiveis","Achievements unavailable"},
 {"O servico Xbox Achievements nao retornou dados.","Xbox Achievements returned no data."},
 {"Nenhuma conquista desbloqueada retornada","No unlocked achievements returned"},
 {"GAMERSCORE OFICIAL","OFFICIAL GAMERSCORE"},
 {"B fisico = A Xbox: confirmar e iniciar jogo","Physical B = Xbox A: confirm and launch game"},
 {"A fisico = B Xbox: voltar","Physical A = Xbox B: back"},
 {"START = Menu | SELECT = Opcoes | FN = Guia Xbox","START = Menu | SELECT = Options | FN = Xbox Guide"},
 {"Analogo esquerdo/direito e gatilhos enviados ao jogo","Left/right sticks and triggers are sent to the game"},
 {"X/Y: sem acao nos menus; X/Y Xbox durante o jogo","X/Y: no menu action; Xbox X/Y during gameplay"},
 {"Tela R36S 640 x 480 | video Cloud 640 x 360","R36S screen 640 x 480 | Cloud video 640 x 360"},
 {"Perfil grafico","Graphics profile"},{"Tema do painel","Dashboard theme"},
 {"Suporte ORBITA","ORBITA Support"},{"Canal de contato do projeto.","Project contact channel."},
 {"PRECISA DE AJUDA?","NEED HELP?"},{"Fale com a equipe ORBITA","Contact the ORBITA team"},{"SUPORTE POR E-MAIL","EMAIL SUPPORT"},
 {"Ao entrar em contato, informe o modelo do aparelho, a versao do ArkOS e descreva o problema. Nunca envie sua senha ou tokens da conta Microsoft.","When contacting support, include your device model, ArkOS version and a description of the issue. Never send your password or Microsoft account tokens."},
 {"Microsoft Rewards","Microsoft Rewards"},{"Consulte seus pontos e resgate premios no painel oficial.","Check your points and redeem rewards on the official dashboard."},
 {"Falha ao gerar QR Code.","Could not generate QR code."},{"PAINEL OFICIAL MICROSOFT","OFFICIAL MICROSOFT DASHBOARD"},
 {"1. Escaneie o QR Code com o celular. 2. Entre na mesma conta Microsoft usada no Xbox. 3. Confira seus pontos e escolha os premios disponiveis para resgate.","1. Scan the QR code with your phone. 2. Sign in with the same Microsoft account used on Xbox. 3. Check your points and available rewards."},
 {"O ORBITA nao consulta saldo nem realiza resgates. As informacoes e transacoes ficam no site oficial.","ORBITA does not read your balance or redeem rewards. All information and transactions remain on the official site."},
 {"Destaques e lancamentos do Xbox Cloud Gaming.","Xbox Cloud Gaming highlights and releases."},{"DESTAQUE","FEATURED"},
 {"Em Breve no Cloud Gaming","Coming soon to Cloud Gaming"},{"EM BREVE","COMING SOON"},
 {"Disponibilidade no Xbox Cloud depende do catalogo e da regiao. A ficha so abre se o catalogo local retornar o titulo.","Xbox Cloud availability depends on the catalog and region. The game page opens only if the local catalog returns the title."},
 {"B: abrir ficha do catalogo","B: Open catalog page"},{"Ficha ainda nao retornada pelo catalogo local.","The local catalog has not returned this game yet."},
 {"POPULARES","POPULAR"},{"ADICIONADOS RECENTEMENTE","RECENTLY ADDED"},
 {"Atualizando catalogo...","Refreshing catalog..."},{"Nenhum jogo nesta secao","No games in this section"},
 {"Obter jogo","Get game"},{"Abra a pagina oficial da Xbox Store pelo QR Code.","Open the official Xbox Store page using the QR code."},
 {"Microsoft Store","Microsoft Store"},{"A: voltar aos detalhes do jogo","A: Back to game details"},
 {"Configuracoes salvas. Aplicadas no proximo jogo.","Settings saved. Applied to the next game."},
 {"Atualizando catalogo e capas...","Refreshing catalog and covers..."},{"Atualizando perfil, amigos e presenca Xbox...","Refreshing Xbox profile, friends and presence..."},
 {"Voltando ao ORBITA","Returning to ORBITA"}
};
static const char *ui_tr(const char *src) {
    if(!src || g_language_index==0)return src;
    for(size_t i=0;i<sizeof(ui_translations)/sizeof(ui_translations[0]);i++)
        if(strcmp(src,ui_translations[i].pt)==0)return ui_translations[i].en;
    return src;
}
static int ui_draw_text(xui_canvas_t *c,int f,int x,int y,uint32_t col,const char *s,int letter,int max_w) {
    return xui_text(c,f,x,y,col,ui_tr(s),letter,max_w);
}
static void ui_draw_center(xui_canvas_t *c,int f,int x,int w,int y,uint32_t col,const char *s,int letter) {
    xui_text_center(c,f,x,w,y,col,ui_tr(s),letter);
}
static int ui_draw_wrap(xui_canvas_t *c,int f,int x,int y,int w,int line_h,int max_lines,int align,uint32_t col,const char *s) {
    return xui_text_wrap(c,f,x,y,w,line_h,max_lines,align,col,ui_tr(s));
}
#define xui_text ui_draw_text
#define xui_text_center ui_draw_center
#define xui_text_wrap ui_draw_wrap

enum { ROW_FEATURED=0, ROW_POPULAR=1, ROW_NEW=2 };
static const char *const g_featured_terms[]={"Fortnite","Stumble Guys"};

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
static xbox_avatar_slot_t *xbox_avatar_slot(const char *key) {
    if(!key||!*key)return NULL;
    for(int i=0;i<XBOX_AVATAR_CACHE;i++) {
        if(g_xbox_avatars[i].id[0]&&strcmp(g_xbox_avatars[i].id,key)==0) {
            g_xbox_avatars[i].age=++g_xbox_avatar_age;
            return &g_xbox_avatars[i];
        }
    }
    int victim=0;
    for(int i=0;i<XBOX_AVATAR_CACHE;i++) {
        if(!g_xbox_avatars[i].id[0]){victim=i;break;}
        if(g_xbox_avatars[i].age<g_xbox_avatars[victim].age)victim=i;
    }
    unsigned char *jpg=NULL;size_t bytes=0;
    if(xbox_services_read_avatar(key,&jpg,&bytes)!=0)return NULL;
    uint32_t *pixels=NULL;int w=0,h=0;
    int rc=decode_jpeg(jpg,bytes,&pixels,&w,&h);free(jpg);
    if(rc!=0)return NULL;
    xbox_avatar_slot_t *slot=&g_xbox_avatars[victim];
    xui_image_t source={pixels,w,h,w,XUI_FMT_XRGB};
    xui_scale_cover(slot->large,64,64,&source);
    xui_scale_cover(slot->small,32,32,&source);
    free(pixels);
    snprintf(slot->id,sizeof(slot->id),"%s",key);
    slot->large_image.px=slot->large;slot->large_image.w=64;slot->large_image.h=64;
    slot->large_image.stride=64;slot->large_image.fmt=XUI_FMT_XRGB;
    slot->small_image.px=slot->small;slot->small_image.w=32;slot->small_image.h=32;
    slot->small_image.stride=32;slot->small_image.fmt=XUI_FMT_XRGB;
    slot->age=++g_xbox_avatar_age;
    return slot;
}
static const xui_image_t *get_xbox_avatar(const char *key,int large) {
    xbox_avatar_slot_t *slot=xbox_avatar_slot(key);
    if(!slot)return NULL;
    return large?&slot->large_image:&slot->small_image;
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
    if(index<0||!out)return 0;
    if(row==ROW_POPULAR)return oc_get_popular(index,out);
    if(row==ROW_NEW)return oc_get_new(index,out);
    if(row!=ROW_FEATURED||index>=2)return 0;
    int slot=0;
    for(size_t i=0;i<sizeof(g_featured_terms)/sizeof(g_featured_terms[0]);i++) {
        if(oc_search_count(g_featured_terms[i])<=0)continue;
        if(slot++==index)return oc_search_get(g_featured_terms[i],0,out);
    }
    return 0;
}
static int row_items_count(int row) {
    if(row==ROW_POPULAR)return oc_count_popular();
    if(row==ROW_NEW)return oc_count_new();
    if(row!=ROW_FEATURED)return 0;
    int n=0;
    for(size_t i=0;i<sizeof(g_featured_terms)/sizeof(g_featured_terms[0]);i++)
        if(oc_search_count(g_featured_terms[i])>0)n++;
    return n;
}
static void rebuild_rows(void) {
    static const char *const titles[ROW_COUNT]={
        "Destaques","Populares na nuvem","Adicionados recentemente"
    };
    for(int row=0;row<ROW_COUNT;row++) {
        int n=row_items_count(row);
        if(n>ROW_LIMIT)n=ROW_LIMIT;
        g_row_map[row]=row;
        g_row_count[row]=0;
        for(int i=0;i<n;i++) {
            oc_game_t *g=&g_games[row][i];
            if(!row_fetch(row,i,g))break;
            g_items[row][i].id=g->product;
            g_items[row][i].name=g->name;
            g_items[row][i].flags=0;
            g_items[row][i].game=i;
            g_row_count[row]++;
        }
        g_rows[row].title=ui_tr(titles[row]);
        g_rows[row].items=g_items[row];
        g_rows[row].n=g_row_count[row];
    }
    g_home.rows=g_rows;
    g_home.nrows=ROW_COUNT;
    if(g_focus_row<0)g_focus_row=0;
    if(g_focus_row>=ROW_COUNT)g_focus_row=ROW_COUNT-1;
    int n=g_row_count[g_focus_row];
    if(g_focus_col>=n)g_focus_col=n>0?n-1:0;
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
        g_status.title=g_language_index?"Sign in to your Microsoft account":"Entre na sua conta Microsoft";
        g_status.text=g_language_index?"Scan the QR code or use your phone/computer to sign in.":"Escaneie o QR ou use o celular/computador para entrar.";
        g_status.url=a->verification_uri;
        g_status.qr_payload=a->verification_uri;
        g_status.code=a->user_code;
        g_status.detail=a->message[0]?a->message:"O código expira automaticamente.";
        g_status.hint=g_language_index?"Y:Cancel":"Y:Cancelar";
    } else if(a->state==MSA_FAILED || a->state==MSA_CANCELLED) {
        g_status.kind=XUI_ST_ERROR;
        g_status.title=g_language_index?(a->state==MSA_CANCELLED?"Sign-in cancelled":"Could not sign in"):(a->state==MSA_CANCELLED?"Login cancelado":"Não foi possível entrar");
        g_status.text=a->error[0]?a->error:(g_language_index?"Check your internet connection and try again.":"Verifique a internet e tente novamente.");
        g_status.detail=a->message;
        g_status.hint=g_language_index?"B:Try again":"B:Tentar novamente";
    } else {
        g_status.kind=XUI_ST_LOADING;
        g_status.title=g_language_index?"Connecting to Microsoft":"Conectando à Microsoft";
        g_status.text=g_language_index?"Preparing secure account authentication.":"Preparando a autenticação segura da sua conta.";
        g_status.detail=a->message[0]?a->message:(g_language_index?"Waiting for the sign-in code.":"Aguarde a geração do código de acesso.");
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
        xui_view_free(g_view);g_view=NULL;free(g_pixels);g_pixels=NULL;
        return -1;
    }
    SDL_SetTextureBlendMode(g_texture,SDL_BLENDMODE_NONE);
    memset(&g_home,0,sizeof(g_home));
    g_home.version="v2.3 SAFE API";
    /* XUI accepts only short A/B/X/Y/Start hints and overlaps long legacy
       labels. Keep the home hint compact; the real navigation is in the hub. */
    unsigned char saved_theme=0;
    if(xc_store_load("ui/theme.dat",&saved_theme,sizeof(saved_theme))==1 && saved_theme<4)
        g_theme_index=saved_theme;
    (void)xc_store_load("ui/language.dat",&g_language_index,sizeof(g_language_index));
    if(g_language_index>1)g_language_index=0;
    (void)xc_store_load("ui/menu-sounds.dat",&g_menu_sounds_enabled,sizeof(g_menu_sounds_enabled));
    if(g_menu_sounds_enabled>1)g_menu_sounds_enabled=1;
    g_home.hint=g_language_index?"B:Action|A:Back":"B:Acao|A:Voltar";
    (void)xc_store_load("stream/bitrate.dat",&g_stream_bitrate_index,sizeof(g_stream_bitrate_index));
    (void)xc_store_load("stream/fps.dat",&g_stream_fps_index,sizeof(g_stream_fps_index));
    /* bitrate.dat is retained as the profile index for backward compatibility. */
    if(g_stream_bitrate_index>2)g_stream_bitrate_index=1;
    if(g_stream_fps_index>1)g_stream_fps_index=1;
    g_home.cover=get_cover;g_home.hero=get_hero;
    g_home.row=0;g_home.col=0;g_home.nrows=0;
    g_home.net_kind=orbita_detect_net_kind();
    g_initialized=1;
    rebuild_rows();
    g_seen_catalog_generation=oc_catalog_generation();
    return 0;
}
void orbita_xui_shutdown(void) {
    if(!g_initialized)return;
    for(int i=0;i<COVER_CACHE;i++)free_cover(&g_covers[i]);
    free(g_hero_pixels);g_hero_pixels=NULL;
    free(g_detail_pixels);g_detail_pixels=NULL;
    g_detail_loaded_slide=-1;
    SDL_DestroyTexture(g_video_texture);g_video_texture=NULL;g_video_active=0;
    xui_view_free(g_view);g_view=NULL;
    SDL_DestroyTexture(g_texture);g_texture=NULL;
    free(g_pixels);g_pixels=NULL;
    g_renderer=NULL;g_initialized=0;
}

enum {
    HUB_HOME=0, HUB_MENU, HUB_SEARCH, HUB_STORE,
    HUB_PROFILE, HUB_FRIENDS, HUB_ACHIEVEMENTS, HUB_SETTINGS,
    HUB_FAVORITES, HUB_RECENT, HUB_MY_GAMES,
    HUB_XBOX_GAMES, HUB_DETAIL, HUB_PREPARING, HUB_OBTAIN,
    HUB_NEWS, HUB_REWARDS, HUB_SUPPORT
};
static int g_hub_page=HUB_HOME;
static int g_hub_dirty=1;
static int g_menu_focus;
static int g_social_focus;
static int g_social_detail;
static int g_search_focus; /* 0 = teclado; 1 = resultados */
static void ui_theme_step(int delta) {
    int next=(int)g_theme_index+delta;
    if(next<0)next=3;
    if(next>3)next=0;
    g_theme_index=(unsigned char)next;
    (void)xc_store_save("ui/theme.dat",&g_theme_index,sizeof(g_theme_index));
    g_hub_dirty=1;
}
static int store_count(void) {
    return g_store_category==0?oc_count_popular():oc_count_new();
}
static int store_get(int index,oc_game_t *out) {
    return g_store_category==0?oc_get_popular(index,out):oc_get_new(index,out);
}
static void hub_nav_focus_for_page(int page) {
    switch(page) {
        case HUB_HOME:g_bottom_nav_focus=0;break;
        case HUB_SEARCH:g_bottom_nav_focus=1;break;
        case HUB_STORE:g_bottom_nav_focus=2;break;
        case HUB_ACHIEVEMENTS:g_bottom_nav_focus=3;break;
        case HUB_PROFILE:g_bottom_nav_focus=4;break;
        case HUB_FRIENDS:g_bottom_nav_focus=5;break;
        case HUB_SETTINGS:g_bottom_nav_focus=6;break;
        case HUB_XBOX_GAMES:g_bottom_nav_focus=2;break;
        default:break;
    }
}
static int g_search_key;
static int g_search_result;
static int g_library_index;
static char g_search_query[64];
static uint32_t g_search_scaled[84*126];
static oc_game_t g_detail_game;
static int g_detail_valid;
static char g_obtain_url[512];
static int g_detail_return_page;
static int g_detail_slide;
static int g_detail_slide_count=1;
static int g_detail_has_screenshots;
static int g_detail_screenshot_indices[3];
static unsigned g_detail_slide_at;
static xui_image_t g_detail_image;
static uint32_t g_detail_scaled[620*349];
static uint32_t g_detail_poster_scaled[152*228];
static int g_xbox_catalog_index;
static char g_prepare_status[160]="Preparando conexão segura com o Xbox Cloud...";
static int g_prepare_failed;
static unsigned g_prepare_anim_tick;

static const char *const g_menu_labels[]={
    "Pesquisar jogos","Catalogo Cloud","Perfil Microsoft",
    "Amigos Xbox","XP e conquistas","Personalizacao",
    "Favoritos","Recentes","Meus Jogos","Catálogo Xbox",
    "Novidades","Rewards","Suporte"
};
static void hub_set_page(int page) {
    if(page< HUB_HOME || page>HUB_SUPPORT)page=HUB_HOME;
    if(g_hub_page==HUB_SEARCH && page!=HUB_SEARCH)SDL_StopTextInput();
    if(g_hub_page!=HUB_SEARCH && page==HUB_SEARCH)SDL_StartTextInput();
    g_hub_page=page;
    g_bottom_nav_active=0;
    if(page!=HUB_MENU)hub_nav_focus_for_page(page);
    if(page==HUB_FAVORITES||page==HUB_RECENT||page==HUB_MY_GAMES)g_library_index=0;
    if(page==HUB_STORE){g_store_category=0;g_store_index=0;}
    if(page==HUB_XBOX_GAMES)g_xbox_catalog_index=0;
    if(page==HUB_FRIENDS){g_social_focus=0;g_social_detail=0;}
    if(page==HUB_DETAIL){g_detail_slide_at=SDL_GetTicks();}
    if(page==HUB_SETTINGS)g_settings_focus=9;
    g_hub_dirty=1;
    if(page==HUB_HOME)xui_view_invalidate(g_view);
}
static void hub_search_changed(void) {
    g_search_result=0;
    g_search_focus=0;
    g_hub_dirty=1;
}
static void hub_search_backspace(void) {
    size_t n=strlen(g_search_query);
    if(n){g_search_query[n-1]=0;hub_search_changed();}
}
static void hub_search_add(const char *text) {
    if(!text||!*text)return;
    size_t n=strlen(g_search_query),cap=sizeof(g_search_query);
    size_t add=strlen(text);
    if(n+add>=cap)return;
    for(size_t i=0;i<add;i++) {
        unsigned char ch=(unsigned char)text[i];
        if(ch>=32 && ch!=127)g_search_query[n++]=(char)ch;
    }
    g_search_query[n]=0;
    hub_search_changed();
}
static void hub_search_activate_key(void) {
    int k=g_search_key;
    if(k>=0 && k<26) {
        char c[2]={(char)('a'+k),0};hub_search_add(c);
    } else if(k==26)hub_search_add(" ");
    else if(k==27)hub_search_backspace();
    else if(k==28){g_search_query[0]=0;hub_search_changed();}
    else if(k==29){g_search_focus=1;g_search_result=0;g_hub_dirty=1;}
}
static void hub_draw_header(const char *title,const char *subtitle) {
    xui_fill(&g_canvas,0,0,XW,XH,XUI_C_BG);
    xui_vgrad(&g_canvas,0,0,XW,190,XUI_C_PANEL,110,0);
    if(g_theme_index==3) {
        /* Low-cost block pattern: a few oversized translucent pixel tiles. */
        xui_fill_a(&g_canvas,704,26,72,72,XUI_RGB(89,126,61),36);
        xui_fill_a(&g_canvas,776,26,72,72,XUI_RGB(124,91,55),42);
        xui_fill_a(&g_canvas,848,98,48,48,XUI_RGB(89,126,61),34);
        xui_fill_a(&g_canvas,632,98,72,48,XUI_RGB(124,91,55),30);
    }
    xui_text(&g_canvas,XUI_F_H2,64,74,ui_accent(),"ORBITA  /  R36S",0,0);
    xui_text(&g_canvas,XUI_F_TITLE,64,132,XUI_C_TEXT,title,0,780);
    if(subtitle)xui_text(&g_canvas,XUI_F_BODY,66,174,XUI_C_DIM,subtitle,0,820);
    xui_fill(&g_canvas,64,194,832,2,XUI_C_BUTTON);
}
static void hub_draw_menu(void) {
    hub_draw_header("Painel principal","Biblioteca, conta Xbox e catalogo Cloud.");
    for(int i=0;i<13;i++) {
        int y=207+i*36;
        uint32_t bg=i==g_menu_focus?ui_accent():XUI_C_PANEL;
        uint32_t fg=i==g_menu_focus?XUI_C_BG:XUI_C_TEXT;
        xui_round_rect(&g_canvas,84,y,792,32,7,bg,245);
        xui_text(&g_canvas,XUI_F_ROW,112,y+22,fg,g_menu_labels[i],0,660);
        xui_text(&g_canvas,XUI_F_LABEL,820,y+22,i==g_menu_focus?XUI_C_BG:XUI_C_DIM,">",0,20);
    }
    xui_text(&g_canvas,XUI_F_LABEL,64,680,XUI_C_DIM,"B: Abrir   A: Voltar   Direcional: navegar",0,0);
}
static const char *hub_key_label(int k) {
    static const char *const special[]={"ESPACO","APAGAR","LIMPAR","BUSCAR"};
    static char letters[26][2];
    if(k>=0&&k<26){letters[k][0]=(char)('A'+k);letters[k][1]=0;return letters[k];}
    if(k>=26&&k<=29)return special[k-26];
    return "";
}
static void hub_draw_search(void) {
    char subtitle[128];
    snprintf(subtitle,sizeof(subtitle),"%d jogo(s) no catalogo cloud. Use o teclado na tela ou um teclado USB.",
             oc_search_count(g_search_query));
    hub_draw_header("Pesquisar jogos",subtitle);
    xui_round_rect(&g_canvas,64,210,832,54,10,XUI_C_PANEL,255);
    xui_text(&g_canvas,XUI_F_ROW,86,245,XUI_C_TEXT,
             g_search_query[0]?g_search_query:"Digite o nome do jogo...",0,780);
    for(int k=0;k<30;k++) {
        int col=k%10,row=k/10,x=76+col*81,y=286+row*52;
        uint32_t bg=(k==g_search_key&&g_search_focus==0)?ui_accent():XUI_C_PANEL;
        uint32_t fg=(k==g_search_key&&g_search_focus==0)?XUI_C_BG:XUI_C_TEXT;
        xui_round_rect(&g_canvas,x,y,73,42,7,bg,245);
        xui_text_center(&g_canvas,XUI_F_LABEL,x,73,y+27,fg,hub_key_label(k),0);
    }
    xui_text(&g_canvas,XUI_F_LABEL,76,458,XUI_C_DIM,
             g_search_focus?"Resultados selecionados":"B: digitar tecla  |  BUSCAR: abrir resultados",0,820);
    int count=oc_search_count(g_search_query);
    int first=(g_search_result/4)*4;
    for(int slot=0;slot<4;slot++) {
        int idx=first+slot;oc_game_t game;
        if(idx>=count||!oc_search_get(g_search_query,idx,&game))continue;
        int x=76+slot*207;
        xui_round_rect(&g_canvas,x,474,180,174,9,XUI_C_PANEL,255);
        const xui_image_t *cover=get_cover(NULL,game.product);
        if(cover) {
            xui_scale_cover(g_search_scaled,84,126,cover);
            xui_image_t scaled={g_search_scaled,84,126,84,XUI_FMT_XRGB};
            xui_blit(&g_canvas,&scaled,x+48,482,5);
        } else {
            xui_round_rect(&g_canvas,x+48,482,84,126,5,XUI_C_PH,255);
            xui_text_center(&g_canvas,XUI_F_LABEL,x+48,84,550,XUI_C_DIM,"CAPA",0);
        }
        hub_draw_game_badges(x+8,478,&game);
        if(g_search_focus&&idx==g_search_result)
            xui_round_frame(&g_canvas,x+43,477,94,135,8,3,ui_accent());
        xui_text_wrap(&g_canvas,XUI_F_LABEL,x+8,628,164,20,1,1,
                      XUI_C_TEXT,game.name);
    }
    if(count==0)xui_text(&g_canvas,XUI_F_BODY,76,540,XUI_C_DIM,
                         "Nenhum jogo encontrado. Limpe a busca ou atualize o catalogo.",0,800);
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,
             g_search_focus?"Esq/Dir: selecionar  B: detalhes  A: menu":
                            "Direcional: escolher  B: digitar  Y: resultados",0,0);
}
static int hub_library_count(void) {
    if(g_hub_page==HUB_FAVORITES)return oc_count_favorites();
    if(g_hub_page==HUB_RECENT)return oc_count_recent();
    return xbox_services_cloud_game_count();
}
static int hub_library_get(int index,oc_game_t *game) {
    if(g_hub_page==HUB_FAVORITES)return oc_get_favorite(index,game);
    if(g_hub_page==HUB_RECENT)return oc_get_recent(index,game);
    if(g_hub_page==HUB_MY_GAMES) {
        xbs_cloud_game_t cloud;
        if(!xbox_services_cloud_game_get(index,&cloud))return 0;
        memset(game,0,sizeof(*game));
        snprintf(game->product,sizeof(game->product),"%s",cloud.product);
        snprintf(game->name,sizeof(game->name),"%s",cloud.name);
        game->is_cloud=1;
        return 1;
    }
    return 0;
}
static void hub_draw_badge(int x,int y,int width,const char *label,uint32_t color) {
    xui_round_rect(&g_canvas,x,y,width,22,6,color,245);
    xui_text_center(&g_canvas,XUI_F_LABEL,x,width,y+15,XUI_C_BG,label,0);
}
static void hub_draw_cloud_icon(int x,int y) {
    uint32_t fg=XUI_C_BG;
    xui_circle(&g_canvas,x+9,y+12,5,fg,255);
    xui_circle(&g_canvas,x+15,y+9,7,fg,255);
    xui_circle(&g_canvas,x+21,y+13,5,fg,255);
    xui_fill(&g_canvas,x+7,y+12,17,7,fg);
}
static void hub_draw_game_badges(int x,int y,const oc_game_t *game) {
    if(!game)return;
    int dx=x;
    if(game->is_cloud) {
        xui_round_rect(&g_canvas,dx,y,26,22,6,ui_accent(),245);
        hub_draw_cloud_icon(dx,y);
        dx+=30;
    }
    if(game->is_console && !game->is_cloud) {
        hub_draw_badge(dx,y,76,"CONSOLE",XUI_C_BUTTON);
        dx+=80;
    }
    xbs_cloud_game_t account;
    if(xbox_services_cloud_game_find(game->product,&account)) {
        if(account.flags&XBS_GAME_OWNED) {hub_draw_badge(dx,y,36,"OWN",XUI_C_BUTTON);dx+=40;}
        if(account.flags&XBS_GAME_GAMEPASS) {hub_draw_badge(dx,y,28,"GP",ui_accent());dx+=32;}
        if(account.flags&XBS_GAME_F2P) {hub_draw_badge(dx,y,36,"F2P",XUI_C_BUTTON);dx+=40;}
    }
}
static void hub_draw_library(void) {
    int favorites=g_hub_page==HUB_FAVORITES;
    int my_games=g_hub_page==HUB_MY_GAMES;
    int count=hub_library_count();
    xbs_status_t xbox; xbox_services_get_status(&xbox);
    char subtitle[160];
    if(my_games)snprintf(subtitle,sizeof(subtitle),"%d jogo(s) liberados na sua conta Xbox para jogar na nuvem.",count);
    else snprintf(subtitle,sizeof(subtitle),"%d jogo(s) salvos neste aparelho. B abre detalhes.",count);
    hub_draw_header(my_games?"Meus Jogos":favorites?"Favoritos":"Jogados recentemente",subtitle);
    if(count<=0) {
        xui_round_rect(&g_canvas,72,238,816,352,14,XUI_C_PANEL,245);
        const char *heading=my_games?(xbox.state==XBS_LOADING?"Sincronizando sua biblioteca Cloud...":xbox.cloud_library_ok?"Nenhum jogo Cloud liberado na conta":"Biblioteca Xbox indisponivel"):
            favorites?"Sua lista de favoritos esta vazia":"Ainda nao ha jogos recentes";
        xui_text(&g_canvas,XUI_F_H2,112,318,XUI_C_TEXT,heading,0,720);
        const char *detail=my_games?(xbox.cloud_library_ok?"Os titulos sao conferidos por um provedor autorizado. Jogos somente de console nao aparecem aqui.":"A biblioteca Xbox nao e consultada nesta previa segura: falta um serviço de publicação autorizado para verificar compras, Game Pass e jogos F2P. A falta de dados nao significa que voce nao possui o jogo."):
            favorites?"Nenhum favorito foi salvo ainda. Os controles de favoritos serão adicionados às opções do jogo.":
                      "Abra um jogo e pressione B na tela de detalhes para iniciar.";
        xui_text_wrap(&g_canvas,XUI_F_BODY,112,378,720,26,3,0,XUI_C_DIM,detail);
    } else {
        if(g_library_index>=count)g_library_index=count-1;
        if(g_library_index<0)g_library_index=0;
        int first=(g_library_index/4)*4;
        for(int slot=0;slot<4;slot++) {
            int index=first+slot;oc_game_t game;
            if(index>=count||!hub_library_get(index,&game))continue;
            int x=48+slot*216;
            xui_round_rect(&g_canvas,x,238,196,360,12,XUI_C_PANEL,250);
            const xui_image_t *cover=get_cover(NULL,game.product);
            if(cover) {
                xui_scale_cover(g_search_scaled,84,126,cover);
                xui_image_t scaled={g_search_scaled,84,126,84,XUI_FMT_XRGB};
                xui_blit(&g_canvas,&scaled,x+56,258,5);
            } else {
                xui_round_rect(&g_canvas,x+56,258,84,126,6,XUI_C_PH,255);
                xui_text_center(&g_canvas,XUI_F_LABEL,x+56,84,326,XUI_C_DIM,"CAPA",0);
            }
            hub_draw_game_badges(x+8,244,&game);
            if(index==g_library_index)xui_round_frame(&g_canvas,x+45,250,106,142,10,3,ui_accent());
            xui_text_wrap(&g_canvas,XUI_F_BODY,x+12,414,172,24,3,0,XUI_C_TEXT,game.name);
            if(my_games)xui_text(&g_canvas,XUI_F_LABEL,x+12,548,ui_accent(),"DISPONIVEL NA NUVEM",0,170);
            else {
                xui_text(&g_canvas,XUI_F_LABEL,x+12,548,ui_accent(),favorites?"FAVORITO":"RECENTE",0,160);
                if(game.favorite)xui_text(&g_canvas,XUI_F_LABEL,x+12,574,XUI_C_DIM,"SALVO",0,160);
            }
        }
        char range[80];
        int first_shown=first+1,last_shown=first+4<count?first+4:count;
        snprintf(range,sizeof(range),"%d-%d de %d",first_shown,last_shown,count);
        xui_text(&g_canvas,XUI_F_LABEL,64,638,XUI_C_DIM,range,0,240);
    }
    if(my_games)xui_text(&g_canvas,XUI_F_LABEL,64,660,XUI_C_DIM,
             "Nuvem   OWN Comprado   GP Game Pass   F2P   CONSOLE",0,820);
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,
             "Esq/Dir: escolher  Cima/Baixo: pagina  B: detalhes  A: voltar",0,0);
}
static void hub_draw_info(const msa_status_t *auth,const xbs_status_t *xbox) {
    const char *title="",*subtitle="";
    switch(g_hub_page) {
        case HUB_STORE:title="Catalogo Cloud";subtitle="Catalogo regional Brasil / pt-BR da nuvem Xbox.";break;
        case HUB_PROFILE:title="Perfil Microsoft";subtitle="Dados reais da conta Xbox autenticada.";break;
        case HUB_FRIENDS:title="Amigos Xbox";subtitle="Online e jogo atual quando a API e a privacidade permitem.";break;
        case HUB_ACHIEVEMENTS:title="XP e conquistas";subtitle="Gamerscore oficial e conquistas retornadas pela conta Xbox.";break;
        default:title="Personalizacao";subtitle="Controles e cor de destaque do painel.";break;
    }
    hub_draw_header(title,subtitle);
    xui_round_rect(&g_canvas,72,228,816,380,14,XUI_C_PANEL,245);
    if(g_hub_page==HUB_STORE) {
        xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Explorar jogos disponiveis na nuvem",0,740);
        xui_text(&g_canvas,XUI_F_BODY,108,340,XUI_C_DIM,"Catalogo carregado: ",0,0);
        char n[32];snprintf(n,sizeof(n),"%d titulo(s)",oc_count());
        xui_text(&g_canvas,XUI_F_BODY,280,340,ui_accent(),n,0,0);
        xui_text_wrap(&g_canvas,XUI_F_BODY,108,398,740,28,3,0,XUI_C_TEXT,
          "A pesquisa usa o catalogo Cloud retornado pela Microsoft. Esta tela ainda nao compra jogos nem faz checkout. Para comprar, use a Microsoft Store oficial; biblioteca e precos da conta ainda nao sao sincronizados aqui.");
    } else if(g_hub_page==HUB_PROFILE) {
        int connected=auth&&auth->state==MSA_AUTHENTICATED;
        if(!connected) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Conta Microsoft desconectada",0,740);
        } else if(!xbox||xbox->state==XBS_IDLE||xbox->state==XBS_LOADING) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Consultando perfil Xbox...",0,740);
            xui_text(&g_canvas,XUI_F_BODY,108,346,XUI_C_DIM,"A consulta roda em segundo plano; a interface continua navegavel.",0,740);
        } else if(!xbox->profile_ok) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Perfil Xbox indisponivel",0,740);
            xui_text_wrap(&g_canvas,XUI_F_BODY,108,346,740,28,4,0,XUI_C_DIM,
                          xbox->error[0]?xbox->error:"O servico nao retornou os dados do perfil.");
        } else {
            const char *gt=xbox->profile.modern_gamertag[0]?xbox->profile.modern_gamertag:xbox->profile.gamertag;
            xui_text(&g_canvas,XUI_F_LABEL,108,278,XUI_C_DIM,"GAMERTAG",0,220);
            const xui_image_t *avatar=get_xbox_avatar("profile",1);
            if(avatar) {
                xui_round_rect(&g_canvas,760,270,80,80,12,XUI_C_BUTTON,255);
                xui_blit(&g_canvas,avatar,768,278,9);
            }
            xui_text(&g_canvas,XUI_F_H2,108,320,ui_accent(),gt,0,620);
            if(xbox->profile.display_name[0]) {
                xui_text(&g_canvas,XUI_F_LABEL,108,366,XUI_C_DIM,"NOME DE EXIBICAO",0,300);
                xui_text(&g_canvas,XUI_F_BODY,108,398,XUI_C_TEXT,xbox->profile.display_name,0,620);
            }
            xui_text(&g_canvas,XUI_F_LABEL,108,450,XUI_C_DIM,"GAMERSCORE",0,240);
            xui_text(&g_canvas,XUI_F_H2,108,490,XUI_C_TEXT,
                     xbox->profile.gamerscore[0]?xbox->profile.gamerscore:"Nao informado",0,280);
            if(xbox->profile.account_tier[0])
                xui_text(&g_canvas,XUI_F_LABEL,460,490,XUI_C_DIM,xbox->profile.account_tier,0,320);
            if(xbox->profile.location[0])
                xui_text(&g_canvas,XUI_F_LABEL,108,548,XUI_C_DIM,xbox->profile.location,0,620);
        }
    } else if(g_hub_page==HUB_FRIENDS) {
        if(!xbox||xbox->state==XBS_IDLE||xbox->state==XBS_LOADING) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Carregando pessoas Xbox...",0,740);
        } else if(!xbox->friends_ok) {
            char self_line[180];
            snprintf(self_line,sizeof(self_line),"Voce: %s | %s%s%s",
                xbox->profile_ok?(xbox->profile.modern_gamertag[0]?xbox->profile.modern_gamertag:xbox->profile.gamertag):"perfil indisponivel",
                xbox->self_presence_ok?(xbox->profile.presence_state[0]?xbox->profile.presence_state:"status indisponivel"):"presenca propria indisponivel",
                xbox->profile.current_game[0]?" | ":"",xbox->profile.current_game[0]?xbox->profile.current_game:"");
            xui_text(&g_canvas,XUI_F_LABEL,108,254,ui_accent(),self_line,0,740);
            xui_text(&g_canvas,XUI_F_H2,108,302,XUI_C_TEXT,"Lista de amigos indisponivel",0,740);
            xui_text_wrap(&g_canvas,XUI_F_BODY,108,346,740,28,4,0,XUI_C_DIM,
                          xbox->error[0]?xbox->error:"A Microsoft nao retornou a lista de pessoas.");
        } else if(xbox->friends_shown==0) {
            char self_line[180];
            snprintf(self_line,sizeof(self_line),"Voce: %s | %s%s%s",
                xbox->profile_ok?(xbox->profile.modern_gamertag[0]?xbox->profile.modern_gamertag:xbox->profile.gamertag):"perfil indisponivel",
                xbox->self_presence_ok?(xbox->profile.presence_state[0]?xbox->profile.presence_state:"status indisponivel"):"presenca propria indisponivel",
                xbox->profile.current_game[0]?" | ":"",xbox->profile.current_game[0]?xbox->profile.current_game:"");
            xui_text(&g_canvas,XUI_F_LABEL,108,254,ui_accent(),self_line,0,740);
            xui_text(&g_canvas,XUI_F_H2,108,302,XUI_C_TEXT,"Nenhum amigo retornado",0,740);
            xui_text(&g_canvas,XUI_F_BODY,108,346,XUI_C_DIM,"Sua presenca propria continua sendo consultada independentemente da lista.",0,740);
        } else {
            char total[64];snprintf(total,sizeof(total),"%d pessoa(s) retornada(s)",xbox->friends_count);
            xui_text(&g_canvas,XUI_F_LABEL,108,250,ui_accent(),total,0,420);
            char account_line[160];
            snprintf(account_line,sizeof(account_line),"Voce: %s | %s%s%s",
                xbox->profile_ok?(xbox->profile.modern_gamertag[0]?xbox->profile.modern_gamertag:xbox->profile.gamertag):"perfil indisponivel",
                xbox->self_presence_ok?(xbox->profile.presence_state[0]?xbox->profile.presence_state:"status indisponivel"):"presenca propria indisponivel",
                xbox->profile.current_game[0]?" | ":"",xbox->profile.current_game[0]?xbox->profile.current_game:"");
            xui_text(&g_canvas,XUI_F_LABEL,108,276,XUI_C_DIM,account_line,0,740);
            for(int i=0;i<xbox->friends_shown;i++) {
                const xbs_friend_t *f=&xbox->friends[i];
                int y=300+i*36;
                if(i==g_social_focus)xui_round_frame(&g_canvas,98,y-28,758,34,7,2,ui_accent());
                const char *name=f->gamertag[0]?f->gamertag:f->display_name;
                const char *activity=f->current_game[0]?f->current_game:f->rich_presence;
                const char *presence=xbox->presence_ok?(f->presence_state[0]?f->presence_state:"Indisponivel"):"Indisponivel";
                uint32_t presence_color=strcasecmp(presence,"online")==0?ui_accent():XUI_C_DIM;
                const xui_image_t *avatar=get_xbox_avatar(f->xuid,0);
                if(avatar) {
                    xui_round_rect(&g_canvas,108,y-23,36,36,8,XUI_C_BUTTON,255);
                    xui_blit(&g_canvas,avatar,110,y-21,5);
                }
                xui_text(&g_canvas,XUI_F_BODY,154,y,XUI_C_TEXT,name,0,350);
                if(f->gamerscore[0])
                    xui_text(&g_canvas,XUI_F_LABEL,505,y,XUI_C_DIM,f->gamerscore,0,75);
                if(activity[0])
                    xui_text(&g_canvas,XUI_F_LABEL,590,y,XUI_C_TEXT,activity,0,185);
                xui_text(&g_canvas,XUI_F_LABEL,790,y,presence_color,presence,0,100);
                if(i+1<xbox->friends_shown)xui_fill(&g_canvas,108,y+13,740,1,XUI_C_BUTTON);
            }
            if(g_social_detail && g_social_focus>=0 && g_social_focus<xbox->friends_shown) {
                const xbs_friend_t *selected=&xbox->friends[g_social_focus];
                const char *selected_name=selected->gamertag[0]?selected->gamertag:selected->display_name;
                char detail[180];
                snprintf(detail,sizeof(detail),"Selecionado: %s | Status: %s | Atividade: %s",selected_name,
                    selected->presence_state[0]?selected->presence_state:"indisponivel",
                    selected->current_game[0]?selected->current_game:(selected->rich_presence[0]?selected->rich_presence:"nenhuma atividade retornada"));
                xui_text_wrap(&g_canvas,XUI_F_LABEL,108,590,740,18,2,0,ui_accent(),detail);
            } else xui_text(&g_canvas,XUI_F_LABEL,108,590,XUI_C_DIM,"Convites pelo overlay oficial Xbox durante o streaming. X: atualizar",0,740);
            if(!xbox->presence_ok)
                xui_text(&g_canvas,XUI_F_LABEL,108,632,XUI_C_DIM,"Presenca indisponivel; privacidade da conta pode ocultar o status.",0,740);
            else if(xbox->friends_count>xbox->friends_shown)
                xui_text(&g_canvas,XUI_F_LABEL,108,632,XUI_C_DIM,"Lista resumida: ate 8 amigos nesta tela.",0,740);
            if(g_notice[0])xui_text_wrap(&g_canvas,XUI_F_LABEL,108,654,740,16,1,0,ui_accent(),g_notice);
        }
    } else if(g_hub_page==HUB_ACHIEVEMENTS) {
        if(!xbox||xbox->state==XBS_IDLE||xbox->state==XBS_LOADING) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Consultando conquistas...",0,740);
        } else if(!xbox->achievements_ok) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Conquistas indisponiveis",0,740);
            xui_text_wrap(&g_canvas,XUI_F_BODY,108,346,740,28,4,0,XUI_C_DIM,
                          xbox->error[0]?xbox->error:"O servico Xbox Achievements nao retornou dados.");
        } else if(xbox->achievements_shown==0) {
            xui_text(&g_canvas,XUI_F_H2,108,282,XUI_C_TEXT,"Nenhuma conquista desbloqueada retornada",0,740);
            xui_text(&g_canvas,XUI_F_BODY,108,346,XUI_C_DIM,"A consulta foi concluida; a conta pode nao ter conquistas visiveis neste servico.",0,740);
        } else {
            char total[64];snprintf(total,sizeof(total),"%d conquista(s) desbloqueada(s)",xbox->achievements_unlocked);
            xui_text(&g_canvas,XUI_F_LABEL,108,260,XUI_C_DIM,"GAMERSCORE OFICIAL",0,260);
            char score_total[48];
            snprintf(score_total,sizeof(score_total),"%s G",
                     xbox->profile_ok&&xbox->profile.gamerscore[0]?xbox->profile.gamerscore:"--");
            xui_text(&g_canvas,XUI_F_H2,372,274,ui_accent(),score_total,0,220);
            xui_text(&g_canvas,XUI_F_LABEL,108,326,ui_accent(),total,0,520);
            for(int i=0;i<xbox->achievements_shown;i++) {
                const xbs_achievement_t *a=&xbox->achievements[i];
                int y=360+i*29;
                xui_text(&g_canvas,XUI_F_BODY,112,y,XUI_C_TEXT,a->name,0,620);
                if(a->gamerscore[0]) {
                    char score[24];snprintf(score,sizeof(score),"%s G",a->gamerscore);
                    xui_text(&g_canvas,XUI_F_LABEL,760,y,ui_accent(),score,0,90);
                }
                if(i+1<xbox->achievements_shown)xui_fill(&g_canvas,108,y+10,740,1,XUI_C_BUTTON);
            }
        }
    } else {
        static const char *const rows[]={
          "B fisico = A Xbox: confirmar e iniciar jogo",
          "A fisico = B Xbox: voltar",
          "START = Menu | SELECT = Opcoes | FN = Guia Xbox",
          "Analogo esquerdo/direito e gatilhos enviados ao jogo",
          "X/Y: sem acao nos menus; X/Y Xbox durante o jogo",
          "Tela R36S 640 x 480 | video Cloud 640 x 360"
        };
        for(int i=0;i<6;i++) {
            int y=264+i*38;
            if(g_settings_focus==i)xui_round_frame(&g_canvas,96,y-25,764,34,7,2,ui_accent());
            xui_text(&g_canvas,XUI_F_LABEL,108,y,XUI_C_TEXT,rows[i],0,740);
        }
        static const char *const bitrate_names[]={"DESEMPENHO 480x270 / 600 kbps","EQUILIBRADO 640x360 / 900 kbps","NITIDEZ 854x480 / 1300 kbps"};
        int by=500,fy=542,ly=584,sy=626;
        xui_round_frame(&g_canvas,96,by-26,764,36,7,g_settings_focus==6?2:1,g_settings_focus==6?ui_accent():XUI_C_BUTTON);
        xui_text(&g_canvas,XUI_F_ROW,108,by,XUI_C_TEXT,"Perfil grafico",0,390);
        xui_text(&g_canvas,XUI_F_LABEL,590,by,ui_accent(),bitrate_names[g_stream_bitrate_index],0,250);
        xui_round_frame(&g_canvas,96,fy-26,764,36,7,g_settings_focus==7?2:1,g_settings_focus==7?ui_accent():XUI_C_BUTTON);
        xui_text(&g_canvas,XUI_F_ROW,108,fy,XUI_C_TEXT,"Tema do painel",0,390);
        xui_text(&g_canvas,XUI_F_LABEL,590,fy,ui_accent(),g_theme_names[g_theme_index],0,250);
        xui_round_frame(&g_canvas,96,ly-26,764,36,7,g_settings_focus==8?2:1,g_settings_focus==8?ui_accent():XUI_C_BUTTON);
        xui_text(&g_canvas,XUI_F_ROW,108,ly,XUI_C_TEXT,"Idioma / Language",0,390);
        xui_text(&g_canvas,XUI_F_LABEL,590,ly,ui_accent(),g_language_index?"English":"Português (Brasil)",0,250);
        xui_round_frame(&g_canvas,96,sy-26,764,36,7,g_settings_focus==9?2:1,g_settings_focus==9?ui_accent():XUI_C_BUTTON);
        xui_text(&g_canvas,XUI_F_ROW,108,sy,XUI_C_TEXT,"Sons de navegacao",0,390);
        xui_text(&g_canvas,XUI_F_LABEL,590,sy,ui_accent(),g_menu_sounds_enabled?"LIGADOS":"DESLIGADOS",0,250);
        xui_text(&g_canvas,XUI_F_LABEL,108,656,XUI_C_DIM,
                 "Perfil grafico: 30 FPS. Idioma e sons salvos automaticamente.",0,740);
    }
    const char *footer = g_hub_page==HUB_FRIENDS ?
        "B: perfil   A: voltar   X: atualizar" :
        (g_hub_page==HUB_SETTINGS ?
            (g_settings_focus<6?"B: atualizar catalogo   A: voltar   Direcional: navegar":"B: salvar   A: voltar   Direcional: ajustar") :
            "A: voltar   |   START: menu");
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,footer,0,0);
}
static void hub_draw_support(void) {
    hub_draw_header("Suporte ORBITA","Canal de contato do projeto.");
    xui_round_rect(&g_canvas,72,228,816,380,14,XUI_C_PANEL,245);
    xui_text(&g_canvas,XUI_F_LABEL,112,290,ui_accent(),"PRECISA DE AJUDA?",0,420);
    xui_text(&g_canvas,XUI_F_H2,112,350,XUI_C_TEXT,"Fale com a equipe ORBITA",0,700);
    xui_text(&g_canvas,XUI_F_LABEL,112,420,XUI_C_DIM,"SUPORTE POR E-MAIL",0,340);
    xui_text(&g_canvas,XUI_F_H2,112,466,ui_accent(),"enzolas140@gmail.com",0,650);
    xui_text_wrap(&g_canvas,XUI_F_BODY,112,520,700,25,3,0,XUI_C_DIM,
        "Ao entrar em contato, informe o modelo do aparelho, a versao do ArkOS e descreva o problema. Nunca envie sua senha ou tokens da conta Microsoft.");
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,"A: voltar   |   START: menu",0,0);
}
static void hub_draw_rewards(const xbs_status_t *xbox) {
    (void)xbox;
    hub_draw_header("Microsoft Rewards","Consulte seus pontos e resgate premios no painel oficial.");
    xui_round_rect(&g_canvas,72,228,816,380,14,XUI_C_PANEL,245);
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    int ok=qrcodegen_encodeText("https://rewards.bing.com",temp,qr,
                                qrcodegen_Ecc_MEDIUM,1,20,
                                qrcodegen_Mask_AUTO,true);
    if(ok) {
        int size=qrcodegen_getSize(qr);
        int scale=6;
        int side=(size+8)*scale;
        int x=108,y=286;
        xui_fill(&g_canvas,x,y,side,side,XUI_RGB(255,255,255));
        for(int yy=0;yy<size;yy++)for(int xx=0;xx<size;xx++)
            if(qrcodegen_getModule(qr,xx,yy))
                xui_fill(&g_canvas,x+(xx+4)*scale,y+(yy+4)*scale,scale,scale,
                         XUI_RGB(12,16,20));
    } else {
        xui_text(&g_canvas,XUI_F_H2,108,360,XUI_C_RED,"Falha ao gerar QR Code.",0,560);
    }
    xui_text(&g_canvas,XUI_F_LABEL,380,278,ui_accent(),"PAINEL OFICIAL MICROSOFT",0,440);
    xui_text(&g_canvas,XUI_F_H2,380,326,XUI_C_TEXT,"Rewards",0,440);
    xui_text_wrap(&g_canvas,XUI_F_BODY,380,374,430,27,4,0,XUI_C_DIM,
        "1. Escaneie o QR Code com o celular. 2. Entre na mesma conta Microsoft usada no Xbox. 3. Confira seus pontos e escolha os premios disponiveis para resgate.");
    xui_text_wrap(&g_canvas,XUI_F_LABEL,380,500,430,22,3,0,XUI_C_DIM,
        "O ORBITA nao consulta saldo nem realiza resgates. As informacoes e transacoes ficam no site oficial.");
    xui_text(&g_canvas,XUI_F_LABEL,108,590,ui_accent(),"rewards.bing.com",0,360);
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,"A: voltar   |   START: menu",0,0);
}
static void hub_draw_news(void) {
    hub_draw_header("Novidades","Destaques e lancamentos do Xbox Cloud Gaming.");
    xui_round_rect(&g_canvas,72,228,816,380,14,XUI_C_PANEL,245);
    oc_game_t gta; int found=oc_search_count("Grand Theft Auto VI")>0 && oc_search_get("Grand Theft Auto VI",0,&gta);
    xui_round_rect(&g_canvas,104,254,218,294,12,XUI_C_BUTTON,255);
    if(found) {
        const xui_image_t *cover=get_cover(NULL,gta.product);
        if(cover) {
            xui_scale_cover(g_detail_scaled,190,270,cover);
            xui_image_t scaled={g_detail_scaled,190,270,190,XUI_FMT_XRGB};
            xui_blit(&g_canvas,&scaled,118,266,8);
        } else xui_text_center(&g_canvas,XUI_F_TITLE,112,202,370,ui_accent(),"VI",0);
    } else xui_text_center(&g_canvas,XUI_F_TITLE,112,202,370,ui_accent(),"VI",0);
    xui_text(&g_canvas,XUI_F_LABEL,356,278,ui_accent(),"DESTAQUE",0,220);
    xui_text(&g_canvas,XUI_F_H2,356,326,XUI_C_TEXT,"Grand Theft Auto VI",0,500);
    xui_round_rect(&g_canvas,356,352,196,28,7,ui_accent(),245);
    xui_text_center(&g_canvas,XUI_F_LABEL,356,196,371,XUI_C_BG,"EM BREVE",0);
    xui_text(&g_canvas,XUI_F_BODY,356,414,XUI_C_TEXT,"Em Breve no Cloud Gaming",0,500);
    xui_text_wrap(&g_canvas,XUI_F_LABEL,356,458,480,22,3,0,XUI_C_DIM,
        "Disponibilidade no Xbox Cloud depende do catalogo e da regiao. A ficha so abre se o catalogo local retornar o titulo.");
    xui_text(&g_canvas,XUI_F_LABEL,356,548,XUI_C_DIM,
        found?"B: abrir ficha do catalogo":"Ficha ainda nao retornada pelo catalogo local.",0,500);
    xui_text(&g_canvas,XUI_F_LABEL,64,686,XUI_C_DIM,"A: voltar   |   START: menu",0,0);
}
static void hub_draw_store(void) {
    int count=store_count();
    char subtitle[160];
    snprintf(subtitle,sizeof(subtitle),
             "Catalogo oficial da nuvem Xbox • mercado Brasil • interface pt-BR • %d jogos nesta secao",
             count);
    hub_draw_header("Catalogo Cloud",subtitle);
    xui_round_rect(&g_canvas,64,210,396,42,9,
                   g_store_category==0?ui_accent():XUI_C_BUTTON,245);
    xui_round_rect(&g_canvas,470,210,396,42,9,
                   g_store_category==1?ui_accent():XUI_C_BUTTON,245);
    xui_text_center(&g_canvas,XUI_F_LABEL,64,396,237,
                    g_store_category==0?XUI_C_BG:XUI_C_TEXT,"POPULARES",0);
    xui_text_center(&g_canvas,XUI_F_LABEL,470,396,237,
                    g_store_category==1?XUI_C_BG:XUI_C_TEXT,"ADICIONADOS RECENTEMENTE",0);
    if(count<=0) {
        xui_round_rect(&g_canvas,72,278,816,300,14,XUI_C_PANEL,245);
        xui_text(&g_canvas,XUI_F_H2,112,360,XUI_C_TEXT,
                 oc_busy()?"Atualizando catalogo...":"Nenhum jogo nesta secao",0,720);
        xui_text_wrap(&g_canvas,XUI_F_BODY,112,416,720,26,3,0,XUI_C_DIM,
                 "O catalogo e publico e regional. O acesso efetivo a cada jogo depende da conta e da disponibilidade na nuvem.");
    } else {
        if(g_store_index>=count)g_store_index=count-1;
        if(g_store_index<0)g_store_index=0;
        int first=(g_store_index/4)*4;
        for(int slot=0;slot<4;slot++) {
            int index=first+slot;oc_game_t game;
            if(index>=count||!store_get(index,&game))continue;
            int x=48+slot*216;
            xui_round_rect(&g_canvas,x,274,196,330,12,XUI_C_PANEL,250);
            const xui_image_t *cover=get_cover(NULL,game.product);
            if(cover) {
                xui_scale_cover(g_search_scaled,84,126,cover);
                xui_image_t scaled={g_search_scaled,84,126,84,XUI_FMT_XRGB};
                xui_blit(&g_canvas,&scaled,x+56,290,6);
            } else {
                xui_round_rect(&g_canvas,x+56,290,84,126,6,XUI_C_PH,255);
                xui_text_center(&g_canvas,XUI_F_LABEL,x+56,84,358,XUI_C_DIM,"CAPA",0);
            }
            if(index==g_store_index)xui_round_frame(&g_canvas,x+46,282,104,142,8,3,ui_accent());
            xui_text_wrap(&g_canvas,XUI_F_BODY,x+10,446,176,22,2,0,XUI_C_TEXT,game.name);
            hub_draw_game_badges(x+8,278,&game);
            xui_round_rect(&g_canvas,x+10,500,68,22,6,ui_accent(),235);
            xui_text_center(&g_canvas,XUI_F_LABEL,x+10,68,516,XUI_C_BG,"CLOUD",0);
            xui_round_rect(&g_canvas,x+84,500,102,22,6,XUI_C_BUTTON,255);
            xui_text_center(&g_canvas,XUI_F_LABEL,x+84,102,516,XUI_C_TEXT,
                            g_store_category==0?"POPULAR":"NOVO",0);
            if(game.favorite)
                xui_text(&g_canvas,XUI_F_LABEL,x+10,562,ui_accent(),"FAVORITO",0,170);
            else
                xui_text(&g_canvas,XUI_F_LABEL,x+10,562,XUI_C_DIM,"CATALOGO BR",0,170);
        }
    }
    xui_text(&g_canvas,XUI_F_LABEL,64,680,XUI_C_DIM,
             "Cima/Baixo: categoria  Esquerda/Direita: jogo  B: detalhes  A: voltar",0,0);
}
static const xui_image_t *hub_detail_art(void) {
    if(!g_detail_valid)return NULL;
    if(g_detail_loaded_slide==g_detail_slide) {
        if(g_detail_pixels)return &g_detail_image;
        const xui_image_t *hero=get_hero(NULL,g_detail_game.product);
        return hero?hero:get_cover(NULL,g_detail_game.product);
    }
    free(g_detail_pixels);g_detail_pixels=NULL;
    g_detail_loaded_slide=g_detail_slide;
    unsigned char *jpg=NULL;size_t bytes=0;
    if(g_detail_has_screenshots &&
       oc_screenshot_read(g_detail_game.product,g_detail_screenshot_indices[g_detail_slide],&jpg,&bytes)==0) {
        int w=0,h=0;uint32_t *px=NULL;
        int rc=decode_jpeg(jpg,bytes,&px,&w,&h);free(jpg);
        if(rc==0) {
            g_detail_pixels=px;
            g_detail_image.px=px;g_detail_image.w=w;g_detail_image.h=h;
            g_detail_image.stride=w;g_detail_image.fmt=XUI_FMT_XRGB;
            return &g_detail_image;
        }
    }
    const xui_image_t *hero=get_hero(NULL,g_detail_game.product);
    return hero?hero:get_cover(NULL,g_detail_game.product);
}
static orbita_cloud_entitlement_t hub_game_entitlement(const oc_game_t *game) {
    if(!game)return ORBITA_CLOUD_ENTITLEMENT_UNKNOWN;
    return xbox_services_cloud_entitlement(game->product,NULL);
}
static int hub_game_is_explicitly_not_owned(const oc_game_t *game) {
    return orbita_cloud_entitlement_may_show_store_qr(hub_game_entitlement(game));
}
static int hub_game_can_attempt_cloud(const oc_game_t *game) {
    if(!game)return 0;
    orbita_cloud_entitlement_t state=hub_game_entitlement(game);
    if(state==ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED)return 0;
    if(game->is_console && !game->is_cloud &&
       state!=ORBITA_CLOUD_ENTITLEMENT_AVAILABLE)return 0;
    return orbita_cloud_entitlement_may_try_cloud(state);
}
static void hub_draw_detail(void) {
    if(!g_detail_valid) {
        hub_draw_header("Detalhes do jogo","Nenhum título selecionado.");
        return;
    }
    hub_draw_header("Detalhes do jogo","Sinopse, arte oficial e capturas do jogo.");
    xui_text(&g_canvas,XUI_F_H2,72,224,XUI_C_TEXT,g_detail_game.name,0,820);
    xui_round_rect(&g_canvas,72,246,166,248,10,XUI_C_PANEL,255);
    const xui_image_t *cover=get_cover(NULL,g_detail_game.product);
    if(cover) {
        xui_scale_cover(g_detail_poster_scaled,152,228,cover);
        xui_image_t poster={g_detail_poster_scaled,152,228,152,XUI_FMT_XRGB};
        xui_blit(&g_canvas,&poster,79,254,6);
    } else {
        xui_round_rect(&g_canvas,79,254,152,228,6,XUI_C_PH,255);
        xui_text_center(&g_canvas,XUI_F_LABEL,79,152,368,XUI_C_DIM,"ARTE OFICIAL",0);
    }
    xui_round_rect(&g_canvas,258,244,630,354,12,XUI_C_PANEL,255);
    const xui_image_t *art=hub_detail_art();
    if(art&&art->px&&art->w>0&&art->h>0) {
        xui_scale_cover(g_detail_scaled,620,349,art);
        xui_image_t slide={g_detail_scaled,620,349,620,XUI_FMT_XRGB};
        xui_blit(&g_canvas,&slide,263,247,7);
    } else {
        xui_text_center(&g_canvas,XUI_F_ROW,278,590,410,XUI_C_DIM,"Imagens do jogo ainda indisponíveis",0);
    }
    char image_label[48];
    snprintf(image_label,sizeof(image_label),"IMAGEM %d / %d",g_detail_slide+1,g_detail_slide_count);
    xui_round_rect(&g_canvas,758,556,116,27,7,XUI_C_BG,220);
    xui_text_center(&g_canvas,XUI_F_LABEL,758,116,575,XUI_C_TEXT,image_label,0);
    hub_draw_game_badges(78,510,&g_detail_game);
    xui_text(&g_canvas,XUI_F_LABEL,78,558,ui_accent(),"SINOPSE",0,250);
    const char *synopsis=g_detail_game.description[0]?g_detail_game.description:
        "A Microsoft não forneceu uma sinopse para este título no catálogo regional.";
    xui_text_wrap(&g_canvas,XUI_F_BODY,78,592,800,24,3,0,XUI_C_TEXT,synopsis);
    orbita_cloud_entitlement_t access=hub_game_entitlement(&g_detail_game);
    const char *action_hint=
        access==ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED?
            "B fisico: obter Store   A fisico: voltar":
        (g_detail_game.is_console&&!g_detail_game.is_cloud&&
         access!=ORBITA_CLOUD_ENTITLEMENT_AVAILABLE)?
            "B fisico: indisponivel   A fisico: voltar":
        (access==ORBITA_CLOUD_ENTITLEMENT_AVAILABLE)?
            "B fisico: jogar   A fisico: voltar":
            "B fisico: verificar Cloud   A fisico: voltar";
    xui_text(&g_canvas,XUI_F_LABEL,72,686,XUI_C_DIM,action_hint,0,0);
}
static void hub_draw_preparing(unsigned now_ms) {
    hub_draw_header("Iniciando sessão","Conectando aos serviços Xbox Cloud Gaming.");
    xui_round_rect(&g_canvas,92,252,776,322,16,XUI_C_PANEL,250);
    xui_text(&g_canvas,XUI_F_H2,132,318,XUI_C_TEXT,
             g_detail_valid?g_detail_game.name:"Preparando jogo",0,690);
    xui_text(&g_canvas,XUI_F_LABEL,132,366,ui_accent(),"PREPARAÇÃO DO SERVIDOR",0,560);
    xui_text_wrap(&g_canvas,XUI_F_BODY,132,414,680,27,3,0,
                  g_prepare_failed?XUI_C_RED:XUI_C_TEXT,
                  g_prepare_status[0]?g_prepare_status:"Solicitando uma sessão segura ao Xbox Cloud...");
    int x=136,y=498,w=688;
    xui_round_rect(&g_canvas,x,y,w,12,6,XUI_C_BUTTON,255);
    if(!g_prepare_failed) {
        int phase=(int)((now_ms/160u)%4u);
        int seg=170,off=(phase*176);
        if(off+seg>w)off=w-seg;
        xui_round_rect(&g_canvas,x+off,y,seg,12,6,ui_accent(),255);
    } else {
        xui_round_rect(&g_canvas,x,y,w,12,6,XUI_C_RED,255);
    }
    const char *hint=g_prepare_failed?"B: tentar novamente   A: detalhes":"A sessão será exibida aqui quando o vídeo chegar.";
    xui_text(&g_canvas,XUI_F_LABEL,132,548,XUI_C_DIM,hint,0,700);
}
static void hub_draw_xbox_catalog(void) {
    int count=oc_count();
    char subtitle[150];
    snprintf(subtitle,sizeof(subtitle),"%d títulos do catálogo Xbox (Cloud e Console). Biblioteca da conta fica em Meus Jogos.",count);
    hub_draw_header("Catálogo Xbox",subtitle);
    if(count<=0) {
        xui_round_rect(&g_canvas,72,272,816,290,14,XUI_C_PANEL,245);
        xui_text(&g_canvas,XUI_F_H2,110,360,XUI_C_TEXT,"Catálogo indisponível",0,700);
        xui_text_wrap(&g_canvas,XUI_F_BODY,110,414,700,26,3,0,XUI_C_DIM,
                      oc_busy()?"Sincronizando a lista pública Xbox...":"Conecte à internet e atualize o catálogo.");
    } else {
        if(g_xbox_catalog_index>=count)g_xbox_catalog_index=count-1;
        if(g_xbox_catalog_index<0)g_xbox_catalog_index=0;
        int first=(g_xbox_catalog_index/4)*4;
        for(int slot=0;slot<4;slot++) {
            int index=first+slot;oc_game_t game;
            if(index>=count||!oc_get(index,&game))continue;
            int x=48+slot*216;
            xui_round_rect(&g_canvas,x,250,196,354,12,XUI_C_PANEL,250);
            const xui_image_t *art=get_cover(NULL,game.product);
            if(art) {
                xui_scale_cover(g_search_scaled,84,126,art);
                xui_image_t scaled={g_search_scaled,84,126,84,XUI_FMT_XRGB};
                xui_blit(&g_canvas,&scaled,x+56,266,6);
            } else {
                xui_round_rect(&g_canvas,x+56,266,84,126,6,XUI_C_PH,255);
                xui_text_center(&g_canvas,XUI_F_LABEL,x+56,84,334,XUI_C_DIM,"CAPA",0);
            }
            hub_draw_game_badges(x+8,258,&game);
            if(index==g_xbox_catalog_index)xui_round_frame(&g_canvas,x+46,258,104,142,8,3,ui_accent());
            xui_text_wrap(&g_canvas,XUI_F_BODY,x+10,420,176,23,3,0,XUI_C_TEXT,game.name);
            xui_text(&g_canvas,XUI_F_LABEL,x+10,552,ui_accent(),
                     game.is_cloud&&game.is_console?"CLOUD + CONSOLE":game.is_cloud?"DISPONÍVEL NA NUVEM":game.is_console?"SOMENTE CONSOLE":"CATÁLOGO",0,178);
        }
    }
    xui_text(&g_canvas,XUI_F_LABEL,64,680,XUI_C_DIM,
             "Esq/Dir: escolher jogo   B: detalhes   A: voltar",0,0);
}
static void hub_open_detail(const oc_game_t *game) {
    if(!game)return;
    g_detail_return_page=g_hub_page;
    g_detail_game=*game;
    /* Library entries can carry entitlement metadata only. Enrich them with
       the public catalog description and image URLs, without changing the
       account's OWN/Game Pass/F2P flags. */
    for(int i=0;i<oc_count();i++) {
        oc_game_t cached;
        if(oc_get(i,&cached)&&!strcmp(cached.product,game->product)) {
            snprintf(g_detail_game.description,sizeof(g_detail_game.description),"%s",cached.description);
            snprintf(g_detail_game.cover_url,sizeof(g_detail_game.cover_url),"%s",cached.cover_url);
            snprintf(g_detail_game.hero_url,sizeof(g_detail_game.hero_url),"%s",cached.hero_url);
            memcpy(g_detail_game.screenshot_url,cached.screenshot_url,sizeof(g_detail_game.screenshot_url));
            break;
        }
    }
    g_detail_valid=1;g_detail_slide=0;g_detail_slide_count=0;g_detail_has_screenshots=0;
    for(int i=0;i<3;i++)if(g_detail_game.screenshot_url[i][0]) {
        unsigned char *probe=NULL;size_t probe_size=0;
        if(oc_screenshot_read(g_detail_game.product,i,&probe,&probe_size)==0) {
            free(probe);
            g_detail_screenshot_indices[g_detail_slide_count++]=i;
        }
    }
    g_detail_has_screenshots=g_detail_slide_count>0;
    if(g_detail_slide_count<1)g_detail_slide_count=1;
    g_detail_loaded_slide=-1;free(g_detail_pixels);g_detail_pixels=NULL;
    g_detail_slide_at=SDL_GetTicks();
    hub_set_page(HUB_DETAIL);
}
static void hub_open_obtain(void) {
    /* Xbox search URL is a safe, title-specific Store fallback. The current
       account APIs expose cloud entitlements, not a purchase/redeem endpoint. */
    static const char hex[]="0123456789ABCDEF";
    char encoded[300];size_t out=0;
    const unsigned char *p=(const unsigned char*)g_detail_game.name;
    while(*p && out+3<sizeof(encoded)) {
        unsigned char c=*p++;
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.') {
            encoded[out++]=(char)c;
        } else if(c==' ') encoded[out++]='+';
        else {encoded[out++]='%';encoded[out++]=hex[c>>4];encoded[out++]=hex[c&15];}
    }
    encoded[out]=0;
    snprintf(g_obtain_url,sizeof(g_obtain_url),
             "https://www.xbox.com/pt-BR/Search?q=%s",encoded);
    hub_set_page(HUB_OBTAIN);
}
static void hub_draw_obtain(void) {
    hub_draw_header("Obter jogo","Abra a pagina oficial da Xbox Store pelo QR Code.");
    xui_round_rect(&g_canvas,76,232,808,390,14,XUI_C_PANEL,250);
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    int ok=qrcodegen_encodeText(g_obtain_url,temp,qr,qrcodegen_Ecc_MEDIUM,
                                1,20,qrcodegen_Mask_AUTO,true);
    if(ok) {
        int size=qrcodegen_getSize(qr);
        int scale=240/(size+8);if(scale<1)scale=1;
        int side=(size+8)*scale;
        int x=112,y=292;
        xui_fill(&g_canvas,x,y,side,side,XUI_RGB(255,255,255));
        for(int yy=0;yy<size;yy++)for(int xx=0;xx<size;xx++)
            if(qrcodegen_getModule(qr,xx,yy))
                xui_fill(&g_canvas,x+(xx+4)*scale,y+(yy+4)*scale,scale,scale,
                         XUI_RGB(12,16,20));
    } else {
        xui_text(&g_canvas,XUI_F_H2,112,340,XUI_C_RED,"Nao foi possivel gerar o QR Code.",0,650);
    }
    xui_text(&g_canvas,XUI_F_H2,400,310,XUI_C_TEXT,"Microsoft Store",0,400);
    xui_text_wrap(&g_canvas,XUI_F_BODY,400,360,420,27,5,0,XUI_C_DIM,
        "Escaneie o codigo com o celular para localizar este jogo na loja oficial. Se for gratuito, conclua o resgate pela Microsoft Store.");
    xui_text_wrap(&g_canvas,XUI_F_LABEL,400,510,420,22,3,0,XUI_C_DIM,
        "O ORBITA ainda nao possui endpoint de compra/resgate autorizado. Nenhuma compra sera feita automaticamente.");
    xui_text(&g_canvas,XUI_F_LABEL,72,686,XUI_C_DIM,"A: voltar aos detalhes do jogo",0,0);
}
static void hub_draw_page(const msa_status_t *auth,const xbs_status_t *xbox,unsigned now_ms) {
    if(g_hub_page==HUB_MENU)hub_draw_menu();
    else if(g_hub_page==HUB_SEARCH)hub_draw_search();
    else if(g_hub_page==HUB_STORE)hub_draw_store();
    else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES)hub_draw_library();
    else if(g_hub_page==HUB_XBOX_GAMES)hub_draw_xbox_catalog();
    else if(g_hub_page==HUB_DETAIL)hub_draw_detail();
    else if(g_hub_page==HUB_PREPARING)hub_draw_preparing(now_ms);
    else if(g_hub_page==HUB_OBTAIN)hub_draw_obtain();
    else if(g_hub_page==HUB_NEWS)hub_draw_news();
    else if(g_hub_page==HUB_REWARDS)hub_draw_rewards(xbox);
    else if(g_hub_page==HUB_SUPPORT)hub_draw_support();
    else hub_draw_info(auth,xbox);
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
    xbs_status_t xbox;xbox_services_get_status(&xbox);
    if(xbox.generation!=g_xbox_generation){
        g_xbox_generation=xbox.generation;
        memset(g_xbox_avatars,0,sizeof(g_xbox_avatars));
        g_hub_dirty=1;
    }
    int authenticated=a.state==MSA_AUTHENTICATED;
    g_home.net_kind=orbita_detect_net_kind();
    int busy=oc_busy(); /* status indicator only; it no longer gates catalog display */
    if(!authenticated && g_hub_page!=HUB_HOME)hub_set_page(HUB_HOME);
    if(authenticated && !g_was_authenticated) {
        g_was_authenticated=1;
        rebuild_rows();
        xbox_services_refresh_async();
        xui_view_invalidate(g_view);
    } else if(!authenticated && g_was_authenticated) {
        g_was_authenticated=0;
        xui_view_invalidate(g_view);
    }
    unsigned catalog_generation=oc_catalog_generation();
    if(catalog_generation!=g_seen_catalog_generation) {
        g_seen_catalog_generation=catalog_generation;
        for(int i=0;i<COVER_CACHE;i++)free_cover(&g_covers[i]);
        free(g_hero_pixels);g_hero_pixels=NULL;g_hero_id[0]=0;
        rebuild_rows();
        g_hub_dirty=1;
    }
    if(authenticated && g_hub_page!=HUB_HOME) {
        if(g_hub_page==HUB_DETAIL&&g_detail_slide_count>1&&
           (Uint32)(now_ms-g_detail_slide_at)>=5200u) {
            g_detail_slide=(g_detail_slide+1)%g_detail_slide_count;
            g_detail_slide_at=now_ms;g_detail_loaded_slide=-1;g_hub_dirty=1;
        }
        if(g_hub_page==HUB_PREPARING &&
           (Uint32)(now_ms-g_prepare_anim_tick)>=120u) {
            g_prepare_anim_tick=now_ms;g_hub_dirty=1;
        }
        if(g_hub_dirty) {
            hub_draw_page(&a,&xbox,now_ms);
            SDL_UpdateTexture(g_texture,NULL,g_pixels,XW*(int)sizeof(uint32_t));
            g_hub_dirty=0;
        }
        SDL_RenderClear(g_renderer);
        SDL_Rect hub_dst={0,0,640,480};
        SDL_RenderCopy(g_renderer,g_texture,NULL,&hub_dst);
        SDL_RenderPresent(g_renderer);
        return;
    }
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
    if(authenticated) {
        static const char *const labels[]={"INICIO","JOGOS","LOJA","XP","PERFIL","SOCIAL","TEMA"};
        static const char *const glyphs[]={"H","G","L","G","P","S","T"};
        const int nav_y=646,nav_h=74,nav_w=XW/7;
        xui_fill_a(&g_canvas,0,nav_y,XW,nav_h,XUI_C_BG,238);
        xui_fill(&g_canvas,0,nav_y,XW,2,XUI_C_BUTTON);
        for(int i=0;i<7;i++) {
            int x=i*nav_w,w=(i==6)?XW-x:nav_w;
            int selected=(i==g_bottom_nav_focus);
            if(selected)xui_round_rect(&g_canvas,x+8,nav_y+7,w-16,nav_h-13,9,XUI_C_BUTTON,230);
            xui_circle(&g_canvas,x+w/2,nav_y+29,10,selected?ui_accent():XUI_C_BUTTON,255);
            xui_text_center(&g_canvas,XUI_F_LABEL,x+w/2-10,20,nav_y+33,
                            selected?XUI_C_BG:XUI_C_TEXT,glyphs[i],0);
            xui_text_center(&g_canvas,XUI_F_LABEL,x+3,w-6,nav_y+61,
                            selected?ui_accent():XUI_C_DIM,labels[i],0);
            if(selected&&g_bottom_nav_active)
                xui_round_frame(&g_canvas,x+5,nav_y+4,w-10,nav_h-7,10,2,ui_accent());
        }
        SDL_Rect dock={0,nav_y,XW,nav_h};
        SDL_UpdateTexture(g_texture,&dock,g_pixels+(size_t)nav_y*XW,
                          XW*(int)sizeof(uint32_t));
    }
    SDL_RenderClear(g_renderer);
    SDL_Rect dst={0,0,640,480};
    SDL_RenderCopy(g_renderer,g_texture,NULL,&dst);
    SDL_RenderPresent(g_renderer);
}
static void show_notice(const char *s) {
    snprintf(g_notice,sizeof(g_notice),"%s",s?s:"");
}
static void hub_play_game(const oc_game_t *game) {
    if(!game)return;
    if(!hub_game_can_attempt_cloud(game)) {
        if(hub_game_is_explicitly_not_owned(game))hub_open_obtain();
        else show_notice("A disponibilidade Cloud nao foi confirmada. A ausencia na biblioteca nao prova que voce nao possui o jogo; nenhum QR de compra foi aberto.");
        g_hub_dirty=1;
        return;
    }
#if !ORBITA_HAS_APPROVED_CLOUD_PROVIDER
    show_notice("O ORBITA 2.3 nao tem API publica aprovada para iniciar jogos no Xbox Cloud. Nenhuma compra foi presumida.");
    g_hub_dirty=1;
    return;
#endif
    /* The cached library is a UI hint, not the final authority: the F2P
       endpoint can be temporarily unavailable. xs_resolve_title performs
       the live GSSV entitlement check and chooses the correct offering before
       any session is created. */
    oc_touch_recent(game->product);
    g_prepare_failed=0;
    snprintf(g_prepare_status,sizeof(g_prepare_status),"Solicitando sessão e validando o acesso ao Xbox Cloud...");
    hub_set_page(HUB_PREPARING);
    if(g_play_callback)g_play_callback(g_stream_user,game->product);
    else {
        g_prepare_failed=1;
        snprintf(g_prepare_status,sizeof(g_prepare_status),"Inicialização do Cloud Gaming indisponível.");
    }
}
void orbita_xui_stream_status(const char *message,int phase) {
    const char *next=message?message:"";
    if(g_hub_page==HUB_PREPARING) {
        int failed=(phase==ORBITA_STREAM_FAILED);
        const char *display=next[0]?next:"Aguardando resposta do Xbox Cloud...";
        if(strcmp(g_prepare_status,display)!=0 || g_prepare_failed!=failed) {
            snprintf(g_prepare_status,sizeof(g_prepare_status),"%s",display);
            g_prepare_failed=failed;
            g_hub_dirty=1;
        }
    } else {
        if(strcmp(g_notice,next)!=0) {
            snprintf(g_notice,sizeof(g_notice),"%s",next);
            if(g_hub_page==HUB_HOME)xui_view_invalidate(g_view);
            else g_hub_dirty=1;
        }
    }
}
void orbita_xui_set_stream_callbacks(void (*play)(void *,const char *),void (*stop)(void *),void *user) {
    g_play_callback=play;g_stop_callback=stop;g_stream_user=user;
}
void orbita_xui_video_frame(const uint8_t *y,const uint8_t *u,const uint8_t *v) {
    if(!g_initialized||!y||!u||!v)return;
    if(!g_video_texture)g_video_texture=SDL_CreateTexture(g_renderer,SDL_PIXELFORMAT_IYUV,
        SDL_TEXTUREACCESS_STREAMING,640,360);
    if(!g_video_texture)return;
    if(SDL_UpdateYUVTexture(g_video_texture,NULL,y,640,u,320,v,320)==0) {
        g_video_active=1;
        /* First video frame replaces the preparation screen; no fake success
           state is shown while the actual server/decoder is still starting. */
    }
}
void orbita_xui_video_stop(void) { g_video_active=0; }
/* Menu effects are mixed by the existing Opus output; no second SDL device. */
void orbita_xui_set_audio_output(orbita_audio_output *audio) {
    g_ui_audio=audio;
    orbita_audio_set_menu_sounds(g_ui_audio,g_menu_sounds_enabled);
}
void orbita_xui_button(SDL_GameControllerButton button) {
    if(!g_video_active && g_menu_sounds_enabled && g_ui_audio) {
        if(button==SDL_CONTROLLER_BUTTON_DPAD_UP || button==SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
           button==SDL_CONTROLLER_BUTTON_DPAD_LEFT || button==SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            orbita_audio_menu_sfx(g_ui_audio,0);
        else if(button==SDL_CONTROLLER_BUTTON_A || button==SDL_CONTROLLER_BUTTON_START ||
                button==SDL_CONTROLLER_BUTTON_GUIDE)
            orbita_audio_menu_sfx(g_ui_audio,1);
        else if(button==SDL_CONTROLLER_BUTTON_B || button==SDL_CONTROLLER_BUTTON_BACK)
            orbita_audio_menu_sfx(g_ui_audio,2);
        else if(button==SDL_CONTROLLER_BUTTON_LEFTSHOULDER || button==SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
            orbita_audio_menu_sfx(g_ui_audio,3);
    }
    if(button==SDL_CONTROLLER_BUTTON_GUIDE){hub_set_page(HUB_MENU);return;}
    msa_status_t a;msa_auth_get_status(&a);
    if(a.state!=MSA_AUTHENTICATED) {
        if(button==SDL_CONTROLLER_BUTTON_A &&
           (a.state==MSA_FAILED || a.state==MSA_CANCELLED)) msa_auth_start();
        else if(button==SDL_CONTROLLER_BUTTON_Y) msa_auth_cancel();
        return;
    }
    if(g_hub_page!=HUB_HOME) {
        int count=oc_search_count(g_search_query);
        switch(button) {
            case SDL_CONTROLLER_BUTTON_START:
                hub_set_page(HUB_MENU);break;
            case SDL_CONTROLLER_BUTTON_BACK:
                /* SELECT físico abre opções/configurações. */
                hub_set_page(HUB_SETTINGS);break;
            case SDL_CONTROLLER_BUTTON_A:
                if(g_hub_page==HUB_MENU) {
                    if(g_menu_focus<6)hub_set_page(HUB_SEARCH+g_menu_focus);
                    else if(g_menu_focus==6)hub_set_page(HUB_FAVORITES);
                    else if(g_menu_focus==7)hub_set_page(HUB_RECENT);
                    else if(g_menu_focus==8)hub_set_page(HUB_MY_GAMES);
                    else if(g_menu_focus==9)hub_set_page(HUB_XBOX_GAMES);
                    else if(g_menu_focus==10)hub_set_page(HUB_NEWS);
                    else if(g_menu_focus==11)hub_set_page(HUB_REWARDS);
                    else hub_set_page(HUB_SUPPORT);
                } else if(g_hub_page==HUB_SEARCH) {
                    if(!g_search_focus)hub_search_activate_key();
                    else {
                        oc_game_t game;
                        if(oc_search_get(g_search_query,g_search_result,&game))hub_open_detail(&game);
                    }
                } else if(g_hub_page==HUB_STORE) {
                    oc_game_t game;
                    if(store_get(g_store_index,&game))hub_open_detail(&game);
                } else if(g_hub_page==HUB_XBOX_GAMES) {
                    oc_game_t game;
                    if(oc_get(g_xbox_catalog_index,&game))hub_open_detail(&game);
                } else if(g_hub_page==HUB_NEWS) {
                    oc_game_t game;
                    if(oc_search_get("Grand Theft Auto VI",0,&game))hub_open_detail(&game);
                    else show_notice("Ficha do GTA VI ainda nao esta no catalogo local.");
                } else if(g_hub_page==HUB_FRIENDS) {
                    g_social_detail=1; g_hub_dirty=1;
                } else if(g_hub_page==HUB_DETAIL) {
                    if(hub_game_is_explicitly_not_owned(&g_detail_game))
                        hub_open_obtain();
                    else if(hub_game_can_attempt_cloud(&g_detail_game))
                        hub_play_game(&g_detail_game);
                    else
                        show_notice("Acesso Cloud desconhecido/indisponivel. QR so aparece apos confirmacao explicita de ausencia de licenca.");
                } else if(g_hub_page==HUB_OBTAIN) {
                    /* QR handoff is intentionally read-only; purchases remain in Store. */
                    show_notice("Conclua a obtencao na Microsoft Store.");
                } else if(g_hub_page==HUB_PREPARING) {
                    if(g_prepare_failed&&g_detail_valid)hub_play_game(&g_detail_game);
                } else if(g_hub_page==HUB_SETTINGS) {
                    if(g_settings_focus>=6 && g_settings_focus<=9) {
                        (void)xc_store_save("stream/bitrate.dat",&g_stream_bitrate_index,sizeof(g_stream_bitrate_index));
                        (void)xc_store_save("ui/theme.dat",&g_theme_index,sizeof(g_theme_index));
                        (void)xc_store_save("ui/language.dat",&g_language_index,sizeof(g_language_index));
                        (void)xc_store_save("ui/menu-sounds.dat",&g_menu_sounds_enabled,sizeof(g_menu_sounds_enabled));
                        show_notice("Configuracoes salvas. Aplicadas no proximo jogo.");
                    } else {oc_refresh_async();show_notice("Atualizando catalogo e capas...");}
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES) {
                    oc_game_t game;
                    if(hub_library_get(g_library_index,&game))hub_open_detail(&game);
                }
                break;
            case SDL_CONTROLLER_BUTTON_B:
                if(g_hub_page==HUB_MENU)hub_set_page(HUB_HOME);
                else if(g_hub_page==HUB_FRIENDS && g_social_detail){g_social_detail=0;g_hub_dirty=1;}
                else if(g_hub_page==HUB_DETAIL)hub_set_page(g_detail_return_page);
                else if(g_hub_page==HUB_OBTAIN)hub_set_page(HUB_DETAIL);
                else if(g_hub_page==HUB_PREPARING&&g_prepare_failed)hub_set_page(HUB_DETAIL);
                else hub_set_page(HUB_MENU);
                break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP:
                if(g_hub_page==HUB_MENU)g_menu_focus=(g_menu_focus+12)%13;
                else if(g_hub_page==HUB_FRIENDS) { xbs_status_t social; xbox_services_get_status(&social); if(social.friends_shown>0)g_social_focus=(g_social_focus+social.friends_shown-1)%social.friends_shown; }
                else if(g_hub_page==HUB_SEARCH) {
                    if(g_search_focus)g_search_focus=0;
                    else g_search_key=(g_search_key+20)%30;
                } else if(g_hub_page==HUB_STORE) {
                    g_store_category=0;g_store_index=0;
                 } else if(g_hub_page==HUB_XBOX_GAMES) {
                    if(g_xbox_catalog_index>=4)g_xbox_catalog_index-=4;
                } else if(g_hub_page==HUB_SETTINGS) {
                    if(g_settings_focus>0)g_settings_focus--;
                } else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES) {
                    if(g_library_index>=4)g_library_index-=4;
                }
                g_hub_dirty=1;break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
                if(g_hub_page==HUB_MENU)g_menu_focus=(g_menu_focus+1)%13;
                else if(g_hub_page==HUB_FRIENDS) { xbs_status_t social; xbox_services_get_status(&social); if(social.friends_shown>0)g_social_focus=(g_social_focus+1)%social.friends_shown; }
                else if(g_hub_page==HUB_SEARCH && !g_search_focus)g_search_key=(g_search_key+10)%30;
                else if(g_hub_page==HUB_STORE) {
                    g_store_category=1;g_store_index=0;
                } else if(g_hub_page==HUB_XBOX_GAMES) {
                    if(g_xbox_catalog_index+4<oc_count())g_xbox_catalog_index+=4;
                } else if(g_hub_page==HUB_SETTINGS) {
                    if(g_settings_focus<9)g_settings_focus++;
                } else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES) {
                    int count=hub_library_count();
                    if(g_library_index+4<count)g_library_index+=4;
                }
                g_hub_dirty=1;break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
                if(g_hub_page==HUB_SEARCH) {
                    if(g_search_focus){if(g_search_result>0)g_search_result--;}
                    else g_search_key=(g_search_key+29)%30;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_STORE) {
                    if(g_store_index>0)g_store_index--;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_XBOX_GAMES) {
                    if(g_xbox_catalog_index>0)g_xbox_catalog_index--;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_DETAIL && g_detail_slide_count>1) {
                    g_detail_slide=(g_detail_slide+g_detail_slide_count-1)%g_detail_slide_count;
                    g_detail_slide_at=SDL_GetTicks();g_detail_loaded_slide=-1;g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==6) {
                    g_stream_bitrate_index=(unsigned char)((g_stream_bitrate_index+2)%3);
                    (void)xc_store_save("stream/bitrate.dat",&g_stream_bitrate_index,sizeof(g_stream_bitrate_index));g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==7) {
                    ui_theme_step(-1);
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==8) {
                    g_language_index=(unsigned char)(1-g_language_index);
                    (void)xc_store_save("ui/language.dat",&g_language_index,sizeof(g_language_index));g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==9) {
                    g_menu_sounds_enabled=(unsigned char)(1-g_menu_sounds_enabled);
                    (void)xc_store_save("ui/menu-sounds.dat",&g_menu_sounds_enabled,sizeof(g_menu_sounds_enabled));
                    orbita_audio_set_menu_sounds(g_ui_audio,g_menu_sounds_enabled);g_hub_dirty=1;
                } else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES) {
                    if(g_library_index>0)g_library_index--;
                    g_hub_dirty=1;
                }
                break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
                if(g_hub_page==HUB_MENU) {
                    g_menu_focus=(g_menu_focus+1)%10;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_SEARCH) {
                    if(g_search_focus){if(g_search_result+1<count)g_search_result++;}
                    else g_search_key=(g_search_key+1)%30;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_STORE) {
                    if(g_store_index+1<store_count())g_store_index++;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_XBOX_GAMES) {
                    if(g_xbox_catalog_index+1<oc_count())g_xbox_catalog_index++;
                    g_hub_dirty=1;
                } else if(g_hub_page==HUB_DETAIL && g_detail_slide_count>1) {
                    g_detail_slide=(g_detail_slide+1)%g_detail_slide_count;
                    g_detail_slide_at=SDL_GetTicks();g_detail_loaded_slide=-1;g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==6) {
                    g_stream_bitrate_index=(unsigned char)((g_stream_bitrate_index+1)%3);
                    (void)xc_store_save("stream/bitrate.dat",&g_stream_bitrate_index,sizeof(g_stream_bitrate_index));g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==7) {
                    ui_theme_step(1);
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==8) {
                    g_language_index=(unsigned char)(1-g_language_index);
                    (void)xc_store_save("ui/language.dat",&g_language_index,sizeof(g_language_index));g_hub_dirty=1;
                } else if(g_hub_page==HUB_SETTINGS && g_settings_focus==9) {
                    g_menu_sounds_enabled=(unsigned char)(1-g_menu_sounds_enabled);
                    (void)xc_store_save("ui/menu-sounds.dat",&g_menu_sounds_enabled,sizeof(g_menu_sounds_enabled));
                    orbita_audio_set_menu_sounds(g_ui_audio,g_menu_sounds_enabled);g_hub_dirty=1;
                } else if(g_hub_page==HUB_FAVORITES||g_hub_page==HUB_RECENT||g_hub_page==HUB_MY_GAMES) {
                    if(g_library_index+1<hub_library_count())g_library_index++;
                    g_hub_dirty=1;
                }
                break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                if(g_hub_page==HUB_DETAIL&&g_detail_slide_count>1) {
                    g_detail_slide=(g_detail_slide+g_detail_slide_count-1)%g_detail_slide_count;
                    g_detail_slide_at=SDL_GetTicks();g_detail_loaded_slide=-1;g_hub_dirty=1;
                }
                break;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                if(g_hub_page==HUB_DETAIL&&g_detail_slide_count>1) {
                    g_detail_slide=(g_detail_slide+1)%g_detail_slide_count;
                    g_detail_slide_at=SDL_GetTicks();g_detail_loaded_slide=-1;g_hub_dirty=1;
                }
                break;
            case SDL_CONTROLLER_BUTTON_X:
                if(g_hub_page==HUB_FRIENDS) { (void)xbox_services_refresh_async(); show_notice("Atualizando perfil, amigos e presenca Xbox..."); g_hub_dirty=1; }
                break;
            default:break;
        }
        return;
    }
    if(button==SDL_CONTROLLER_BUTTON_START) {hub_set_page(HUB_MENU);return;}
    if(button==SDL_CONTROLLER_BUTTON_BACK) {hub_set_page(HUB_SETTINGS);return;}
    if(g_bottom_nav_active) {
        if(button==SDL_CONTROLLER_BUTTON_DPAD_LEFT)
            g_bottom_nav_focus=(g_bottom_nav_focus+6)%7;
        else if(button==SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            g_bottom_nav_focus=(g_bottom_nav_focus+1)%7;
        else if(button==SDL_CONTROLLER_BUTTON_DPAD_UP) {
            g_bottom_nav_active=0;
            g_focus_row=ROW_COUNT-1;
            g_focus_col=0;
            g_home.row=g_focus_row;g_home.col=g_focus_col;
        } else if(button==SDL_CONTROLLER_BUTTON_A) {
            static const int pages[]={HUB_HOME,HUB_SEARCH,HUB_STORE,HUB_ACHIEVEMENTS,HUB_PROFILE,HUB_FRIENDS,HUB_SETTINGS};
            hub_set_page(pages[g_bottom_nav_focus]);
        } else if(button==SDL_CONTROLLER_BUTTON_B) {
            g_bottom_nav_active=0;
        }
        xui_view_invalidate(g_view);
        return;
    }
    int changed=0;
    switch(button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            if(g_focus_row>0){g_focus_row--;g_focus_col=0;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            if(g_focus_row+1<g_home.nrows){g_focus_row++;g_focus_col=0;changed=1;}
            else g_bottom_nav_active=1;
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            if(g_focus_col>0){g_focus_col--;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            if(g_focus_row<g_home.nrows && g_focus_col+1<g_row_count[g_focus_row]){g_focus_col++;changed=1;}break;
        case SDL_CONTROLLER_BUTTON_A: {
            oc_game_t game;
            if(current_game(&game))hub_open_detail(&game);
            break;
        }
        case SDL_CONTROLLER_BUTTON_X:
        case SDL_CONTROLLER_BUTTON_Y:
            /* X e Y ficam sem acao conforme o mapeamento solicitado. */
            break;
        case SDL_CONTROLLER_BUTTON_B:
            if(g_stop_callback)g_stop_callback(g_stream_user);
            orbita_xui_video_stop();
            show_notice("Voltando ao ORBITA");
            break;
        default:break;
    }
    if(changed){g_home.row=g_focus_row;g_home.col=g_focus_col;show_notice("");}
}
void orbita_xui_text(const char *utf8) {
    if(g_hub_page==HUB_SEARCH && utf8) {
        hub_search_add(utf8);
        g_search_focus=1;
        g_hub_dirty=1;
    }
}
void orbita_xui_key(SDL_Keycode key) {
    if(g_hub_page==HUB_SEARCH && key==SDLK_BACKSPACE) {
        hub_search_backspace();return;
    }
    switch(key) {
        case SDLK_UP:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_UP);break;
        case SDLK_DOWN:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);break;
        case SDLK_LEFT:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);break;
        case SDLK_RIGHT:orbita_xui_button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);break;
        case SDLK_RETURN:case SDLK_SPACE:orbita_xui_button(SDL_CONTROLLER_BUTTON_A);break;
        case SDLK_ESCAPE:orbita_xui_button(SDL_CONTROLLER_BUTTON_B);break;
        case SDLK_BACKSPACE:if(g_hub_page==HUB_SEARCH)hub_search_backspace();break;
        default:break;
    }
}
