#include "fb.h"
#include "font.h"
#include "log.h"
#include "stand.h"
#include "string.h"

static void fb_put_pixel(uint32_t *pixel_buffer, uint32_t x, uint32_t y, uint32_t width, uint32_t color) {
    uint32_t *position = (uint32_t *)(pixel_buffer + y * width + x);
    *position          = color;
}

int fb_fill_rect(uint32_t *pixel_buffer, uint32_t x, uint32_t y, uint32_t rect_width, uint32_t rect_height, uint32_t stride, uint32_t buf_height, uint32_t color) {

    if (x + rect_width > stride || y + rect_height > buf_height) {
        LOG("[FB][FILL_RECT]: x: %d + width: %d or y: %d + height: %d are higher than boundaries\n", x, rect_width, y, buf_height);
        return STATUS_ERROR;
    }

    for (uint32_t i = 0; i < rect_width; i++) {
        for (uint32_t j = 0; j < rect_height; j++) {
            fb_put_pixel(pixel_buffer, x + i, y + j, stride, color);
        }
    }

    return STATUS_OK;
}

int fb_clear(uint32_t *pixel_buffer, uint32_t width, uint32_t height, uint32_t color) {
    return fb_fill_rect(pixel_buffer, 0, 0, width, height, width, height, color);
}

int fb_scroll_down(uint32_t *pixel_buffer, uint32_t x, uint32_t y,
                   uint32_t width, uint32_t height, uint32_t stride,
                   uint32_t color) {
    if (pixel_buffer == NULL || height <= FONT_HEIGHT) {
        return STATUS_ERROR;
    }

    for (uint32_t row = 0; row < height - FONT_HEIGHT; row++) {
        memmove(
            pixel_buffer + (y + row) * stride + x,
            pixel_buffer + (y + row + FONT_HEIGHT) * stride + x,
            width * sizeof(uint32_t));
    }

    for (uint32_t row = height - FONT_HEIGHT; row < height; row++)
        for (uint32_t col = 0; col < width; col++)
            fb_put_pixel(pixel_buffer, x + col, y + row, stride, color);

    return STATUS_OK;
}

static void fb_draw_char(uint32_t *pixel_buffer, uint32_t x, uint32_t y, uint32_t width, char c, uint32_t fg_color, uint32_t bg_color) {
    const uint8_t *glyph = (uint8_t *)PC_FACE_MODERNDOS_8x16[(uint8_t)c];

    if (c == '\0' || c == '\n' || c == '\t' || x >= width) {
        return;
    }

    for (int row = 0; row < FONT_HEIGHT; row++) {
        uint8_t byte = glyph[row];
        for (int col = 0; col < FONT_WIDTH; col++) {
            uint8_t bit    = byte & (0x80 >> col);
            uint32_t color = bit != 0 ? fg_color : bg_color;
            fb_put_pixel(pixel_buffer, x + col, y + row, width, color);
        }
    }
}

void fb_draw_string(uint32_t *pixel_buffer, uint32_t x, uint32_t y, uint32_t width, const char *str, uint32_t fg_color, uint32_t bg_color) {

    if (str == NULL || x >= width) {
        LOG("[GFX][DRAW_TEXT]: str not provided or dimensions are invalid\n");
        return;
    }

    while (*str != '\0') {
        fb_draw_char(pixel_buffer, x, y, width, *str, fg_color, bg_color);
        x += FONT_WIDTH;
        str++;
    }
}
