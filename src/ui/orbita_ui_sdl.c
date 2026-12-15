#define _POSIX_C_SOURCE 200809L
#include "orbita_ui_sdl.h"

#include <stdlib.h>
#include <string.h>

#define XUI_WIDTH 1280
#define XUI_HEIGHT 720
#define XUI_MAX_ROWS 4
#define XUI_MAX_ITEMS 1024

struct orbita_ui_sdl {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int output_width, output_height;
    uint32_t *pixels;
    xui_canvas_t canvas;
    xui_view_t *view;
    xui_item_t *items[XUI_MAX_ROWS];
    xui_row_t rows[XUI_MAX_ROWS];
    xui_home_data_t home;
    int row_count;
    orbita_ui_image_provider_fn image_provider;
    void *image_user;
};

static const xui_image_t *image_lookup(void *user, const char *id, int kind) {
    orbita_ui_sdl_t *ui = (orbita_ui_sdl_t *)user;
    if (!ui || !ui->image_provider) return NULL;
    return ui->image_provider(ui->image_user, id, kind);
}
static const xui_image_t *cover_lookup(void *user, const char *id) {
    return image_lookup(user, id, ORBITA_UI_COVER);
}
static const xui_image_t *hero_lookup(void *user, const char *id) {
    return image_lookup(user, id, ORBITA_UI_HERO);
}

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
    ui->home.rows = ui->rows;
    ui->home.nrows = 0;
    ui->home.version = "ARKOS GPL PORT";
    ui->home.hint = "A Jogar   B Voltar   Y Atualizar";
    ui->home.net_kind = 0;
    ui->home.cover = cover_lookup;
    ui->home.hero = hero_lookup;
    ui->home.u = ui;
    return ui;
}

void orbita_ui_sdl_set_rows(orbita_ui_sdl_t *ui, const orbita_ui_row_t *rows, int row_count) {
    if (!ui) return;
    if (row_count < 0) row_count = 0;
    if (row_count > XUI_MAX_ROWS) row_count = XUI_MAX_ROWS;

    for (int r = 0; r < XUI_MAX_ROWS; ++r) {
        free(ui->items[r]);
        ui->items[r] = NULL;
        memset(&ui->rows[r], 0, sizeof(ui->rows[r]));
    }

    for (int r = 0; r < row_count; ++r) {
        int count = rows ? rows[r].count : 0;
        if (count < 0) count = 0;
        if (count > XUI_MAX_ITEMS) count = XUI_MAX_ITEMS;
        if (count && (!rows || !rows[r].games)) count = 0;

        ui->items[r] = count ? (xui_item_t *)calloc((size_t)count, sizeof(xui_item_t)) : NULL;
        if (count && !ui->items[r]) count = 0;

        for (int i = 0; i < count; ++i) {
            const orbita_ui_game_t *game = &rows[r].games[i];
            ui->items[r][i].id = game->id ? game->id : "";
            ui->items[r][i].name = game->name ? game->name : ui->items[r][i].id;
            ui->items[r][i].flags = game->flags;
            ui->items[r][i].game = game->game_index;
        }
        ui->rows[r].title = rows && rows[r].title ? rows[r].title : "Jogos na nuvem";
        ui->rows[r].items = ui->items[r];
        ui->rows[r].n = count;
    }

    ui->row_count = row_count;
    ui->home.rows = ui->rows;
    ui->home.nrows = row_count;
    if (ui->home.row >= row_count) ui->home.row = row_count > 0 ? row_count - 1 : 0;
    ui->home.col = 0;
    ui->home.rows_gen++;
    ui->home.img_gen++;
    xui_view_invalidate(ui->view);
}

void orbita_ui_sdl_set_games(orbita_ui_sdl_t *ui, const orbita_ui_game_t *games, int count) {
    orbita_ui_row_t row = { "Jogos na nuvem", games, count };
    orbita_ui_sdl_set_rows(ui, &row, 1);
}

void orbita_ui_sdl_set_image_provider(orbita_ui_sdl_t *ui,
                                      orbita_ui_image_provider_fn provider, void *user) {
    if (!ui) return;
    ui->image_provider = provider;
    ui->image_user = user;
    ui->home.img_gen++;
    xui_view_invalidate(ui->view);
}

void orbita_ui_sdl_set_image_generation(orbita_ui_sdl_t *ui, unsigned generation) {
    if (!ui || ui->home.img_gen == generation) return;
    ui->home.img_gen = generation;
    xui_view_invalidate(ui->view);
}

void orbita_ui_sdl_set_focus(orbita_ui_sdl_t *ui, int row, int column) {
    if (!ui || ui->row_count <= 0) return;
    if (row < 0) row = 0;
    if (row >= ui->row_count) row = ui->row_count - 1;
    int count = ui->rows[row].n;
    if (column < 0) column = 0;
    if (count > 0 && column >= count) column = count - 1;
    ui->home.row = row;
    ui->home.col = column;
    xui_view_invalidate(ui->view);
}

void orbita_ui_sdl_get_focus(const orbita_ui_sdl_t *ui, int *row, int *column) {
    if (!ui) return;
    if (row) *row = ui->home.row;
    if (column) *column = ui->home.col;
}

int orbita_ui_sdl_get_visible(const orbita_ui_sdl_t *ui,
                              const char **products, int max_products) {
    if (!ui || !products || max_products <= 0) return 0;
    const xui_item_t *visible[XUI_MAX_ITEMS];
    int n = xui_home_visible(ui->view, &ui->home, visible, XUI_MAX_ITEMS);
    if (n > max_products) n = max_products;
    for (int i = 0; i < n; ++i) products[i] = visible[i] ? visible[i]->id : NULL;
    return n;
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

int orbita_ui_sdl_render_status(orbita_ui_sdl_t *ui, const xui_status_t *status,
                                uint32_t now_ms, int *animating) {
    if (!ui || !status || !ui->renderer || !ui->texture || !ui->view) return -1;
    xui_rect_t dirty = xui_status_frame(ui->view, &ui->canvas, status, &ui->home,
                                        now_ms, animating);
    if (xui_rect_empty(dirty)) return 0;

    SDL_Rect update = { dirty.x, dirty.y, dirty.w, dirty.h };
    const uint8_t *pixels = (const uint8_t *)(ui->pixels +
        (size_t)dirty.y * XUI_WIDTH + (size_t)dirty.x);
    if (SDL_UpdateTexture(ui->texture, &update, pixels,
                          XUI_WIDTH * (int)sizeof(uint32_t)) != 0)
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
    for (int r = 0; r < XUI_MAX_ROWS; ++r) free(ui->items[r]);
    free(ui->pixels);
    free(ui);
}
