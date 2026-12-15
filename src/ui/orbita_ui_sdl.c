#define _POSIX_C_SOURCE 200809L
#include "orbita_ui_sdl.h"
#include "xui.h"

#include <stdlib.h>
#include <string.h>

#define XUI_WIDTH 1280
#define XUI_HEIGHT 720

struct orbita_ui_sdl {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int output_width, output_height;
    uint32_t *pixels;
    xui_canvas_t canvas;
    xui_view_t *view;
    xui_item_t *items;
    xui_row_t row;
    xui_home_data_t home;
    int item_count;
};

orbita_ui_sdl_t *orbita_ui_sdl_create(SDL_Renderer *renderer, int output_width, int output_height) {
    if (!renderer || output_width <= 0 || output_height <= 0) return NULL;
    orbita_ui_sdl_t *ui = (orbita_ui_sdl_t *)calloc(1, sizeof(*ui));
    if (!ui) return NULL;
    ui->renderer = renderer;
    ui->output_width = output_width;
    ui->output_height = output_height;
    ui->pixels = (uint32_t *)calloc((size_t)XUI_WIDTH * XUI_HEIGHT, sizeof(uint32_t));
    ui->view = xui_view_new(XUI_WIDTH, XUI_HEIGHT);
    ui->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888,
                                    SDL_TEXTUREACCESS_STREAMING, XUI_WIDTH, XUI_HEIGHT);
    if (!ui->pixels || !ui->view || !ui->texture) {
        orbita_ui_sdl_destroy(ui);
        return NULL;
    }
    SDL_SetTextureBlendMode(ui->texture, SDL_BLENDMODE_NONE);
    xui_canvas_init(&ui->canvas, ui->pixels, XUI_WIDTH, XUI_HEIGHT, XUI_WIDTH);
    ui->home.rows = &ui->row;
    ui->home.nrows = 1;
    ui->home.version = "ARKOS GPL PORT";
    ui->home.hint = "A Jogar   B Voltar   Y Buscar";
    ui->home.net_kind = 0;
    ui->row.title = "Jogos na nuvem";
    ui->row.items = NULL;
    ui->row.n = 0;
    return ui;
}

void orbita_ui_sdl_set_games(orbita_ui_sdl_t *ui, const orbita_ui_game_t *games, int count) {
    if (!ui) return;
    if (count < 0) count = 0;
    if (count > 256) count = 256;
    xui_item_t *items = count ? (xui_item_t *)calloc((size_t)count, sizeof(*items)) : NULL;
    if (count && !items) return;
    for (int i = 0; i < count; ++i) {
        items[i].id = games[i].id ? games[i].id : "";
        items[i].name = games[i].name ? games[i].name : items[i].id;
        items[i].flags = games[i].flags;
        items[i].game = games[i].game_index;
    }
    free(ui->items);
    ui->items = items;
    ui->item_count = count;
    ui->row.items = items;
    ui->row.n = count;
    ui->home.rows_gen++;
    ui->home.img_gen++;
    xui_view_invalidate(ui->view);
}

void orbita_ui_sdl_set_focus(orbita_ui_sdl_t *ui, int row, int column) {
    if (!ui) return;
    if (row < 0) row = 0;
    if (row >= ui->home.nrows) row = ui->home.nrows - 1;
    if (column < 0) column = 0;
    if (ui->item_count && column >= ui->item_count) column = ui->item_count - 1;
    ui->home.row = row;
    ui->home.col = column;
}

void orbita_ui_sdl_set_network(orbita_ui_sdl_t *ui, int kind) {
    if (ui) ui->home.net_kind = kind < 0 ? 0 : (kind > 2 ? 2 : kind);
}

int orbita_ui_sdl_render(orbita_ui_sdl_t *ui, uint32_t now_ms, int *animating) {
    if (!ui || !ui->renderer || !ui->texture || !ui->view) return -1;
    xui_rect_t dirty = xui_home_frame(ui->view, &ui->canvas, &ui->home, NULL, now_ms, animating);
    if (xui_rect_empty(dirty)) return 0;

    SDL_Rect update = { dirty.x, dirty.y, dirty.w, dirty.h };
    const uint8_t *pixels = (const uint8_t *)(ui->pixels + (size_t)dirty.y * XUI_WIDTH + dirty.x);
    if (SDL_UpdateTexture(ui->texture, &update, pixels, XUI_WIDTH * (int)sizeof(uint32_t)) != 0)
        return -1;

    if (SDL_SetRenderDrawColor(ui->renderer, 0, 0, 0, 255) != 0) return -1;
    if (SDL_RenderClear(ui->renderer) != 0) return -1;
    int draw_w = ui->output_width;
    int draw_h = draw_w * 9 / 16;
    if (draw_h > ui->output_height) {
        draw_h = ui->output_height;
        draw_w = draw_h * 16 / 9;
    }
    SDL_Rect target = { (ui->output_width - draw_w) / 2,
                        (ui->output_height - draw_h) / 2, draw_w, draw_h };
    if (SDL_RenderCopy(ui->renderer, ui->texture, NULL, &target) != 0) return -1;
    SDL_RenderPresent(ui->renderer);
    return 1;
}

void orbita_ui_sdl_destroy(orbita_ui_sdl_t *ui) {
    if (!ui) return;
    if (ui->texture) SDL_DestroyTexture(ui->texture);
    if (ui->view) xui_view_free(ui->view);
    free(ui->pixels);
    free(ui->items);
    free(ui);
}
