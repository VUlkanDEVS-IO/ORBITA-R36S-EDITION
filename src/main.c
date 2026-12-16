#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <SDL.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "orbita_ui_sdl.h"
#include "orbita_runtime.h"
#include "orbita_input.h"
#include "orbita_h264.h"
#include "xc_native.h"
#include "login_task.h"
#include "xc_catalog.h"
#include "xc_port.h"
#include "xui.h"

#define SCREEN_W 640
#define SCREEN_H 480
#define VIDEO_MAX_W 1280
#define VIDEO_MAX_H 720
#define VIDEO_BYTES ((size_t)VIDEO_MAX_W * VIDEO_MAX_H + \
    2u * ((VIDEO_MAX_W + 1u) / 2u) * ((VIDEO_MAX_H + 1u) / 2u))

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_video_texture;
static Uint32 g_video_texture_format;
static uint8_t *g_video_planar; /* allocated only when SDL lacks NV12 upload */
static orbita_ui_sdl_t *g_ui;
static uint64_t g_video_serial;
static int g_video_width, g_video_height;
static uint32_t g_last_keyframe_request;
static uint32_t g_last_stats_log;
static uint32_t g_previous_video_drops;
static uint64_t g_upload_time_sum_us, g_upload_time_max_us;
static uint32_t g_upload_time_samples;
static uint64_t g_present_time_sum_us, g_present_time_max_us;
static uint32_t g_present_time_samples;
static uint64_t g_frames_uploaded_window, g_frames_uploaded_total;
static uint64_t g_frames_skipped_window, g_frames_skipped_total;
static uint64_t g_frame_age_sum_us, g_frame_age_max_us;
static uint32_t g_frame_age_samples;
static int g_runtime_ready;
static int g_streaming;
static int g_catalog_worker_started;
static uint32_t g_last_input_tick;
static orbita_input_state_t g_previous_input;
static uint32_t g_last_nav_tick;
static int g_previous_nav_x, g_previous_nav_y;
static int g_input_connection_logged;
static char g_current_title[48];
static char g_current_name[64];
static char g_state_line[256];
static unsigned g_seen_state;
static xcc_rows_t g_rows;
static orbita_ui_game_t g_ui_games[XCC_NROWS][XCC_ALL_MAX];
static orbita_ui_row_t g_ui_rows[XCC_NROWS];
static xui_image_t g_ui_images[2];

/* Native ORBITA hook: login/catalogue workers share the non-streaming
   background slot; POSIX still needs to report them to the session manager. */
int xc_hw3_other_owner(void) {
    return lt_login_running() || xcc_bg_running();
}

static void log_line(const char *text) {
    fprintf(stderr, "[ORBITA-ARKOS] %s\n", text ? text : "");
}

static int network_kind(void) {
    struct ifaddrs *list = NULL;
    int result = 0;
    if (getifaddrs(&list) != 0) return 0;
    for (struct ifaddrs *it = list; it; it = it->ifa_next) {
        if (!it->ifa_name || !it->ifa_addr ||
            it->ifa_addr->sa_family != AF_INET ||
            !(it->ifa_flags & IFF_UP) ||
            (it->ifa_flags & IFF_LOOPBACK)) continue;
        if (strstr(it->ifa_name, "wlan") || strstr(it->ifa_name, "wl")) {
            result = 2;
            break;
        }
        result = 1;
    }
    freeifaddrs(list);
    return result;
}

static const xui_image_t *catalog_image(void *unused, const char *product, int kind) {
    (void)unused;
    if (!product || !*product) return NULL;
    const xcc_image_t *image = kind == ORBITA_UI_HERO
        ? xcc_hero_get(product) : xcc_cover_get(product);
    if (!image || !image->px || image->w <= 0 || image->h <= 0) return NULL;
    xui_image_t *out = &g_ui_images[kind == ORBITA_UI_HERO ? 1 : 0];
    out->px = image->px;
    out->w = image->w;
    out->h = image->h;
    out->stride = image->w;
    out->fmt = XUI_FMT_UIRGB;
    return out;
}

static void update_catalog_view(void) {
    if (!g_ui) return;
    if (xcc_rows_copy(&g_rows)) {
        for (int row = 0; row < XCC_NROWS; ++row) {
            int count = g_rows.row[row].n;
            if (count < 0) count = 0;
            if (count > XCC_ALL_MAX) count = XCC_ALL_MAX;
            for (int i = 0; i < count; ++i) {
                const xcc_item_t *item = &g_rows.row[row].items[i];
                g_ui_games[row][i].id = item->product;
                g_ui_games[row][i].name = item->name;
                g_ui_games[row][i].flags = item->flags;
                g_ui_games[row][i].game_index = i;
            }
            g_ui_rows[row].title = g_rows.row[row].title;
            g_ui_rows[row].games = g_ui_games[row];
            g_ui_rows[row].count = count;
        }
        orbita_ui_sdl_set_rows(g_ui, g_ui_rows, XCC_NROWS);
    }

    orbita_ui_sdl_set_image_generation(g_ui, xcc_seq());

    const char *visible[96];
    int n = orbita_ui_sdl_get_visible(g_ui, visible, 96);
    if (n > 0) xcc_want(XCC_COVER, visible, n);

    int row = 0, col = 0;
    orbita_ui_sdl_get_focus(g_ui, &row, &col);
    if (row >= 0 && row < XCC_NROWS && col >= 0 && col < g_rows.row[row].n) {
        const char *product = g_rows.row[row].items[col].product;
        if (product && *product) {
            const char *hero[] = { product };
            xcc_want(XCC_HERO, hero, 1);
        }
    }
}

static uint64_t video_monotonic_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void draw_video(void) {
    if (!g_renderer) return;
    const uint8_t *frame = NULL;
    int width = 0, height = 0, y_stride = 0, uv_stride = 0;
    uint64_t frame_serial = g_video_serial;
    uint64_t published_at_us = 0;
    int result = orbita_runtime_acquire_video_nv12(&frame, &width, &height,
        &y_stride, &uv_stride, &frame_serial, &published_at_us);
    if (result < 0) {
        log_line("falha ao adquirir frame NV12 do decoder");
    } else if (result == 1 && frame && width > 0 && height > 0) {
        if (!g_video_texture || width != g_video_width || height != g_video_height) {
            if (g_video_texture) SDL_DestroyTexture(g_video_texture);
            g_video_texture = NULL;
            g_video_texture_format = 0;
#if SDL_VERSION_ATLEAST(2, 0, 16)
            g_video_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_NV12,
                SDL_TEXTUREACCESS_STREAMING, width, height);
            if (g_video_texture) g_video_texture_format = SDL_PIXELFORMAT_NV12;
#endif
            if (!g_video_texture) {
                g_video_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_IYUV,
                    SDL_TEXTUREACCESS_STREAMING, width, height);
                if (g_video_texture) g_video_texture_format = SDL_PIXELFORMAT_IYUV;
            }
            g_video_width = width;
            g_video_height = height;
        }

        uint64_t upload_started_us = video_monotonic_us();
        uint64_t frame_age_us = upload_started_us >= published_at_us
            ? upload_started_us - published_at_us : 0;
        int upload_ok = 0;
        if (g_video_texture && g_video_texture_format == SDL_PIXELFORMAT_NV12) {
#if SDL_VERSION_ATLEAST(2, 0, 16)
            const uint8_t *y = frame;
            const uint8_t *uv = frame + (size_t)y_stride * (size_t)height;
            upload_ok = SDL_UpdateNVTexture(g_video_texture, NULL,
                                             y, y_stride, uv, uv_stride) == 0;
#endif
        } else if (g_video_texture && g_video_texture_format == SDL_PIXELFORMAT_IYUV) {
            size_t y_bytes = (size_t)y_stride * (size_t)height;
            size_t c_stride = (size_t)width / 2u;
            size_t c_bytes = c_stride * (size_t)(height / 2);
            size_t planar_bytes = y_bytes + 2u * c_bytes;
            if (!g_video_planar) g_video_planar = (uint8_t *)malloc(VIDEO_BYTES);
            if (g_video_planar && planar_bytes <= VIDEO_BYTES) {
                memcpy(g_video_planar, frame, y_bytes);
                const uint8_t *src_uv = frame + y_bytes;
                uint8_t *u = g_video_planar + y_bytes;
                uint8_t *v = u + c_bytes;
                for (int row = 0; row < height / 2; ++row) {
                    const uint8_t *src = src_uv + (size_t)row * uv_stride;
                    uint8_t *ur = u + (size_t)row * c_stride;
                    uint8_t *vr = v + (size_t)row * c_stride;
                    int col = 0;
#if defined(__aarch64__) || defined(__ARM_NEON)
                    for (; col + 16 <= width / 2; col += 16) {
                        uint8x16x2_t uv = vld2q_u8(src + (size_t)col * 2u);
                        vst1q_u8(ur + col, uv.val[0]);
                        vst1q_u8(vr + col, uv.val[1]);
                    }
#endif
                    for (; col < width / 2; ++col) {
                        ur[col] = src[col * 2];
                        vr[col] = src[col * 2 + 1];
                    }
                }
                upload_ok = SDL_UpdateYUVTexture(g_video_texture, NULL,
                    g_video_planar, y_stride, u, (int)c_stride, v, (int)c_stride) == 0;
            }
        }
        uint64_t upload_elapsed_us = video_monotonic_us() - upload_started_us;
        g_upload_time_sum_us += upload_elapsed_us;
        if (upload_elapsed_us > g_upload_time_max_us) g_upload_time_max_us = upload_elapsed_us;
        g_upload_time_samples++;
        if (upload_ok) {
            if (frame_serial > g_video_serial + 1u) {
                uint64_t skipped = frame_serial - g_video_serial - 1u;
                g_frames_skipped_window += skipped;
                g_frames_skipped_total += skipped;
            }
            g_frames_uploaded_window++;
            g_frames_uploaded_total++;
            g_frame_age_sum_us += frame_age_us;
            if (frame_age_us > g_frame_age_max_us) g_frame_age_max_us = frame_age_us;
            g_frame_age_samples++;
            g_video_serial = frame_serial;
        } else {
            const char *sdl_error = SDL_GetError();
            log_line(sdl_error && *sdl_error ? sdl_error : "falha ao enviar frame para textura SDL");
        }
        /* SDL_Update*Texture copies synchronously; release before present. */
        orbita_runtime_release_video_nv12();
    }

    orbita_runtime_stats_t stats;
    orbita_runtime_stats(&stats);
    uint32_t now = SDL_GetTicks();
    if (stats.video_need_keyframe && now - g_last_keyframe_request >= 500) {
        xn_request_keyframe(0);
        g_last_keyframe_request = now;
    }

    SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_renderer);
    if (g_video_texture) {
        int draw_w = SCREEN_W;
        int draw_h = draw_w * g_video_height / g_video_width;
        if (draw_h > SCREEN_H) {
            draw_h = SCREEN_H;
            draw_w = draw_h * g_video_width / g_video_height;
        }
        SDL_Rect target = { (SCREEN_W - draw_w) / 2, (SCREEN_H - draw_h) / 2,
                            draw_w, draw_h };
        SDL_RenderCopy(g_renderer, g_video_texture, NULL, &target);
    }
    uint64_t present_started_us = video_monotonic_us();
    SDL_RenderPresent(g_renderer);
    uint64_t present_elapsed_us = video_monotonic_us() - present_started_us;
    g_present_time_sum_us += present_elapsed_us;
    if (present_elapsed_us > g_present_time_max_us) g_present_time_max_us = present_elapsed_us;
    g_present_time_samples++;
}

static void draw_status(int kind, const char *title, const char *text,
                        const char *url, const char *code,
                        const char *detail, const char *hint) {
    xui_status_t status;
    memset(&status, 0, sizeof(status));
    status.kind = kind;
    status.title = title;
    status.text = text;
    status.url = url;
    status.code = code;
    status.detail = detail;
    status.hint = hint;
    status.progress = -1;
    int animating = 0;
    (void)orbita_ui_sdl_render_status(g_ui, &status, SDL_GetTicks(), &animating);
}

static void draw_home(void) {
    int animating = 0;
    (void)orbita_ui_sdl_render(g_ui, SDL_GetTicks(), &animating);
}

static void move_focus(int dx, int dy) {
    int row = 0, col = 0;
    orbita_ui_sdl_get_focus(g_ui, &row, &col);
    if (row < 0) row = 0;
    if (row >= XCC_NROWS) row = XCC_NROWS - 1;
    if (dy) {
        row += dy;
        if (row < 0) row = 0;
        if (row >= XCC_NROWS) row = XCC_NROWS - 1;
        int count = g_rows.row[row].n;
        if (col >= count) col = count > 0 ? count - 1 : 0;
    }
    if (dx) {
        int count = g_rows.row[row].n;
        col += dx;
        if (count <= 0) col = 0;
        else if (col < 0) col = 0;
        else if (col >= count) col = count - 1;
    }
    orbita_ui_sdl_set_focus(g_ui, row, col);
}

static int begin_native_runtime(void) {
    if (g_runtime_ready) return 0;
    if (orbita_runtime_init(2500) != 0) return -1;
    g_runtime_ready = 1;
    return 0;
}

static int launch_selected_game(void) {
    int row = 0, col = 0;
    orbita_ui_sdl_get_focus(g_ui, &row, &col);
    if (row < 0 || row >= XCC_NROWS || col < 0 || col >= g_rows.row[row].n) {
        log_line("selecione um jogo do catálogo primeiro");
        return -1;
    }
    const xcc_item_t *game = &g_rows.row[row].items[col];
    if (!game->id[0] || !game->product[0]) return -1;

    if (lt_login_running()) {
        log_line("login Xbox ainda está em andamento");
        return -1;
    }

    if (g_catalog_worker_started && xcc_bg_running()) {
        xcc_bg_stop();
        uint32_t deadline = SDL_GetTicks() + 5000;
        while (xcc_bg_running() && (int32_t)(SDL_GetTicks() - deadline) < 0)
            SDL_Delay(10);
    }
    if (xcc_bg_running()) {
        log_line("worker do catálogo ainda não liberou a rede");
        return -1;
    }

    if (begin_native_runtime() != 0) {
        log_line("não consegui iniciar o runtime de áudio/vídeo/WebRTC");
        return -1;
    }

    char session_id[48] = {0};
    int current = xn_session(session_id, sizeof(session_id), NULL, 0);
    if (current == XN_SESS_PAUSED && strcmp(session_id, game->id) == 0) {
        if (orbita_runtime_resume(game->id) == XN_OK) {
            snprintf(g_current_title, sizeof(g_current_title), "%s", game->id);
            snprintf(g_current_name, sizeof(g_current_name), "%s", game->name);
            g_streaming = 1;
            return 0;
        }
        orbita_runtime_stop();
        return -1;
    }
    if (current == XN_SESS_PAUSED && strcmp(session_id, game->id) != 0)
        orbita_runtime_stop();

    /* DELETE/detach is asynchronous in the upstream state machine. Wait for
       its explicit ready signal instead of making the user press A twice. */
    uint32_t deadline = SDL_GetTicks() + 10000;
    while (!xn_can_play() && (int32_t)(SDL_GetTicks() - deadline) < 0)
        SDL_Delay(10);
    if (!xn_can_play()) {
        log_line("a sessão anterior ainda está encerrando; tente novamente");
        return -1;
    }

    int f2p = (game->flags & XA_F_ADPLAY) != 0;
    int rc = orbita_runtime_play(game->id, game->name, f2p);
    if (rc != XN_OK) {
        char msg[96];
        snprintf(msg, sizeof(msg), "xn_play falhou: %d", rc);
        log_line(msg);
        return -1;
    }

    snprintf(g_current_title, sizeof(g_current_title), "%s", game->id);
    snprintf(g_current_name, sizeof(g_current_name), "%s", game->name);
    xcc_mru_touch(game->id);
    g_video_serial = 0;
    g_streaming = 1;
    return 0;
}

/* Poll the opened SDL controller/joystick directly. The menu must own an
   input handle before a game is launched; otherwise raw R36S joysticks never
   generate controller-button events for the home screen. */
static void poll_controller_input(void) {
    orbita_input_state_t in;
    orbita_input_poll(&in);

    if (!in.connected) {
        memset(&g_previous_input, 0, sizeof(g_previous_input));
        g_previous_nav_x = g_previous_nav_y = 0;
        return;
    }

    if (!g_input_connection_logged) {
        log_line("controle SDL detectado; leitura por polling ativa");
        g_input_connection_logged = 1;
    }

    if (g_streaming) {
        if (in.view && in.menu && !(g_previous_input.view && g_previous_input.menu)) {
            (void)orbita_runtime_pause();
            g_streaming = 0;
        }
        g_previous_input = in;
        return;
    }

    int dx = 0, dy = 0;
    if (in.dpad_left) dx = -1;
    else if (in.dpad_right) dx = 1;
    else if (in.dpad_up) dy = -1;
    else if (in.dpad_down) dy = 1;
    else {
        if (in.left_x < -0.55f) dx = -1;
        else if (in.left_x > 0.55f) dx = 1;
        else if (in.left_y > 0.55f) dy = -1;
        else if (in.left_y < -0.55f) dy = 1;
    }

    uint32_t now = SDL_GetTicks();
    if ((dx || dy) &&
        (dx != g_previous_nav_x || dy != g_previous_nav_y ||
         now - g_last_nav_tick >= 180u)) {
        move_focus(dx, dy);
        g_last_nav_tick = now;
    }
    g_previous_nav_x = dx;
    g_previous_nav_y = dy;

    if (in.a && !g_previous_input.a) {
        if (!lt_login_running()) (void)launch_selected_game();
    }
    if (in.b && !g_previous_input.b) {
        if (lt_login_running()) lt_cancel();
    }
    if (in.y && !g_previous_input.y) {
        if (!lt_login_running() && !g_catalog_worker_started) (void)lt_start();
    }

    g_previous_input = in;
}

static void handle_key(const SDL_KeyboardEvent *key) {
    if (key->repeat) return;
    if (g_streaming) {
        if (key->type == SDL_KEYDOWN && key->keysym.sym == SDLK_ESCAPE) {
            (void)orbita_runtime_pause();
            g_streaming = 0;
        }
        return;
    }
    if (key->type != SDL_KEYDOWN) return;
    switch (key->keysym.sym) {
        case SDLK_UP: move_focus(0, -1); break;
        case SDLK_DOWN: move_focus(0, 1); break;
        case SDLK_LEFT: move_focus(-1, 0); break;
        case SDLK_RIGHT: move_focus(1, 0); break;
        case SDLK_RETURN:
        case SDLK_SPACE: (void)launch_selected_game(); break;
        case SDLK_ESCAPE: if (lt_login_running()) lt_cancel(); break;
        case SDLK_y:
            if (!lt_login_running() && !g_catalog_worker_started) {
                (void)lt_start();
            }
            break;
        default: break;
    }
}

static void update_login_and_home(void) {
    lt_snap_t login;
    memset(&login, 0, sizeof(login));
    lt_snapshot(&login);

    if (login.phase == LT_DONE && !g_catalog_worker_started) {
        g_catalog_worker_started = (xcc_bg_start() == 0);
        if (!g_catalog_worker_started) log_line("não consegui iniciar o worker do catálogo");
    }

    xcc_poll();
    update_catalog_view();

    if (login.phase == LT_RUNNING) {
        int kind = login.code[0] ? XUI_ST_LOGIN : XUI_ST_LOADING;
        draw_status(kind,
                    login.code[0] ? "Entrar na conta Microsoft" : "Conectando à Microsoft",
                    login.code[0] ? "Use o endereço abaixo e informe o código para autorizar esta sessão." : "Preparando autenticação e catálogo Xbox...",
                    login.uri, login.code, login.status,
                    "B Cancelar");
        return;
    }
    if (login.phase == LT_FAILED) {
        draw_status(XUI_ST_ERROR, "Não foi possível entrar", login.err,
                    NULL, NULL, "Y para tentar novamente", "B Voltar");
        return;
    }
    if (login.phase != LT_DONE) {
        draw_status(XUI_ST_LOGIN, "Conta Microsoft", "Pressione Y para iniciar o login do Xbox.",
                    NULL, NULL, "O token salvo será reutilizado quando válido.", "Y Entrar");
        return;
    }

    char state[256] = {0};
    unsigned seq = xn_state_line(state, sizeof(state));
    if (seq && seq != g_seen_state) {
        g_seen_state = seq;
        snprintf(g_state_line, sizeof(g_state_line), "%s", state);
    }
    int session = xn_session(NULL, 0, NULL, 0);
    if (session == XN_SESS_STARTING || session == XN_SESS_ENDING) {
        draw_status(session == XN_SESS_ENDING ? XUI_ST_BUSY : XUI_ST_STARTING,
                    session == XN_SESS_ENDING ? "Encerrando sessão" : "Preparando jogo",
                    g_state_line[0] ? g_state_line : "Conectando ao Xbox Cloud Gaming...",
                    NULL, NULL, g_current_name, "B Voltar");
        return;
    }
    if (session == XN_SESS_PLAYING && !g_streaming) {
        g_streaming = 1;
    }
    draw_home();
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    g_window = SDL_CreateWindow("ORBITA - R36S",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        SCREEN_W, SCREEN_H, SDL_WINDOW_FULLSCREEN);
    if (!g_window) {
        g_window = SDL_CreateWindow("ORBITA - R36S",
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            SCREEN_W, SCREEN_H, 0);
    }
    if (!g_window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_Quit();
        return 3;
    }

    g_renderer = SDL_CreateRenderer(g_window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_renderer) g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    if (!g_renderer) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_window);
        SDL_Quit();
        return 4;
    }

    g_ui = orbita_ui_sdl_create(g_renderer, SCREEN_W, SCREEN_H);
    if (!g_ui) {
        fprintf(stderr, "Falha ao iniciar o XUI original.\n");
        SDL_DestroyRenderer(g_renderer);
        SDL_DestroyWindow(g_window);
        SDL_Quit();
        return 5;
    }
    orbita_ui_sdl_set_image_provider(g_ui, catalog_image, NULL);
    orbita_ui_sdl_set_network(g_ui, network_kind());

    /* Open the built-in R36S controller while still on the home screen. */
    if (orbita_input_init() != 0)
        log_line("SDL input indisponivel; teclado continua ativo");

    xcc_config_t catalog_config;
    xcc_config_defaults(&catalog_config);
    if (xcc_init(&catalog_config) != 0) {
        log_line("catálogo não inicializado; verificando cache/login");
    }
    update_catalog_view();

    /* Try the saved Microsoft refresh token first; upstream requests a new
       device code only if the token is absent or expired. */
    (void)lt_start();

    log_line("ORBITA SDL2 / XUI original / WebRTC Linux iniciado.");
    int running = 1;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
                handle_key(&event.key);
            else if (event.type == SDL_CONTROLLERDEVICEADDED ||
                     event.type == SDL_CONTROLLERDEVICEREMOVED ||
                     event.type == SDL_JOYDEVICEADDED ||
                     event.type == SDL_JOYDEVICEREMOVED) {
                if (!g_streaming) update_catalog_view();
            }
        }

        /* Poll raw joystick and mapped GameController alike on every frame. */
        poll_controller_input();

        if (g_streaming) {
            uint32_t now = SDL_GetTicks();
            if (now - g_last_input_tick >= 8) {
                orbita_runtime_input_tick();
                g_last_input_tick = now;
            }
            int session = xn_session(NULL, 0, NULL, 0);
            if (session == XN_SESS_PLAYING) {
                draw_video();
                uint32_t now = SDL_GetTicks();
                if (now - g_last_stats_log >= 1000) {
                    orbita_runtime_stats_t stats;
                    orbita_runtime_stats(&stats);
                    uint32_t dropped_per_second = stats.video_drops - g_previous_video_drops;
                    uint64_t upload_avg = g_upload_time_samples
                        ? g_upload_time_sum_us / g_upload_time_samples : 0;
                    uint64_t present_avg = g_present_time_samples
                        ? g_present_time_sum_us / g_present_time_samples : 0;
                    uint64_t frame_age_avg = g_frame_age_samples
                        ? g_frame_age_sum_us / g_frame_age_samples : 0;
                    fprintf(stderr,
                        "[ORBITA-ARKOS][FPS] dec=%u upload=%llu/s(total=%llu) "
                        "skipped=%llu(total=%llu) age_us=%llu/%llu %dx%d backend=%s hw=%d "
                        "drops=%u(+%u/s) q=%u decode_us=%llu/%llu queue_us=%llu/%llu "
                        "publish_us=%llu/%llu upload_us=%llu/%llu present_us=%llu/%llu audio_underruns=%u\n",
                        stats.decoder_fps,
                        (unsigned long long)g_frames_uploaded_window,
                        (unsigned long long)g_frames_uploaded_total,
                        (unsigned long long)g_frames_skipped_window,
                        (unsigned long long)g_frames_skipped_total,
                        (unsigned long long)frame_age_avg,
                        (unsigned long long)g_frame_age_max_us,
                        stats.video_width, stats.video_height,
                        stats.video_backend == ORBITA_H264_BACKEND_ROCKCHIP_MPP ? "MPP-verified" : (stats.video_backend == ORBITA_H264_BACKEND_FFMPEG ? "FFmpeg" : "MPP-probing"),
                        stats.video_hardware_verified, stats.video_drops, dropped_per_second,
                        stats.queue_depth,
                        (unsigned long long)stats.decode_time_us_avg,
                        (unsigned long long)stats.decode_time_us_max,
                        (unsigned long long)stats.queue_wait_us_avg,
                        (unsigned long long)stats.queue_wait_us_max,
                        (unsigned long long)stats.publish_time_us_avg,
                        (unsigned long long)stats.publish_time_us_max,
                        (unsigned long long)upload_avg,
                        (unsigned long long)g_upload_time_max_us,
                        (unsigned long long)present_avg,
                        (unsigned long long)g_present_time_max_us,
                        stats.audio_underruns);
                    g_previous_video_drops = stats.video_drops;
                    g_frames_uploaded_window = g_frames_skipped_window = 0;
                    g_frame_age_sum_us = g_frame_age_max_us = 0;
                    g_frame_age_samples = 0;
                    g_upload_time_sum_us = g_upload_time_max_us = 0;
                    g_upload_time_samples = 0;
                    g_present_time_sum_us = g_present_time_max_us = 0;
                    g_present_time_samples = 0;
                    g_last_stats_log = now;
                }
            } else if (session == XN_SESS_STARTING) {
                draw_status(XUI_ST_STARTING, "Preparando jogo",
                            "Estabelecendo WebRTC e aguardando o primeiro quadro...",
                            NULL, NULL, g_current_name, "B Voltar");
            } else {
                g_streaming = 0;
                if (session == XN_SESS_ENDING)
                    draw_status(XUI_ST_BUSY, "Encerrando sessão", g_state_line,
                                NULL, NULL, g_current_name, "A Voltar");
                else
                    draw_home();
            }
        } else {
            update_login_and_home();
            SDL_Delay(4);
        }
    }

    if (g_streaming) orbita_runtime_stop();
    if (g_runtime_ready) orbita_runtime_shutdown();
    if (g_catalog_worker_started && xcc_bg_running()) {
        xcc_bg_stop();
        uint32_t deadline = SDL_GetTicks() + 5000;
        while (xcc_bg_running() && (int32_t)(SDL_GetTicks() - deadline) < 0)
            SDL_Delay(10);
    }
    if (lt_login_running()) {
        lt_cancel();
        uint32_t deadline = SDL_GetTicks() + 5000;
        while (lt_login_running() && (int32_t)(SDL_GetTicks() - deadline) < 0)
            SDL_Delay(10);
    }
    xcc_shutdown();
    if (g_video_texture) SDL_DestroyTexture(g_video_texture);
    free(g_video_planar);
    orbita_input_shutdown();
    orbita_ui_sdl_destroy(g_ui);
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    return 0;
}
