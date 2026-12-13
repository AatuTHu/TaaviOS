#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>

#define MAX_REGIONS 255
#define RESERVED_REGION_ID 0
#define PRIMARY_VIEWPORT_ID 0

typedef struct gfx_region_t {
    int id;
    int struct_key;
    char *str;
    uint32_t width;
    uint32_t height;
    uint32_t cursor_x;
    uint32_t cursor_y;
    uint32_t offset_x;
    uint32_t offset_y;
    uint32_t padding_x;
    uint32_t padding_y;
    uint32_t border_width;
    uint32_t border_color;
    uint32_t fg_color;
    uint32_t bg_color;
} gfx_region_t;

extern gfx_region_t *gfx_regions[MAX_REGIONS];
extern uintptr_t *pixaddr;

static inline void gfx_clamp_horizontal(gfx_region_t *child) {
    uint32_t min_x = child->offset_x + child->border_width + child->padding_x;
    uint32_t max_x = child->offset_x + child->width - child->border_width - child->padding_x;

    if (child->cursor_x < min_x)
        child->cursor_x = min_x;
    if (child->cursor_x > max_x)
        child->cursor_x = max_x;
}

static inline void gfx_clamp_vertical(gfx_region_t *child) {
    uint32_t min_y = child->offset_y + child->border_width + child->padding_y;
    uint32_t max_y = child->offset_y + child->height - child->border_width - child->padding_y;

    if (child->cursor_y < min_y)
        child->cursor_y = min_y;
    if (child->cursor_y > max_y)
        child->cursor_y = max_y;
}

int gfx_init();
int gfx_create_viewport(int x, int y, int w, int h);
int gfx_register_region(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t fg, uint32_t bg, const char *str);
int gfx_resize_viewport(uint32_t region_id, int w, int h);
int gfx_move_viewport(uint32_t region_id, int x, int y);
void gfx_release_regions_and_viewport();
int gfx_delete_region(uint32_t region_id);
int gfx_draw_borders(uint32_t region_id);

int gfx_draw_text(uint32_t region_id, const char *text, uint32_t len);
void gfx_draw_text_at(uint32_t region_id, uint32_t x, uint32_t y, const char *str);
void gfx_draw_text_to_region(uint32_t region_id, const char *str);
int scroll_down(gfx_region_t *entry);
int gfx_clear_region(uint32_t region_id);
int gfx_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color);
int gfx_draw_sprite(int x, int y, int width, int height, uint32_t scale, uint32_t *sprite);
int gfx_reset_cursor(uint32_t region_id);
#endif
