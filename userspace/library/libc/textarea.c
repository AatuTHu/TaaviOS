#include "textarea.h"
#include "font.h"
#include "log.h"
#include "malloc.h"
#include "render.h"
#include "shared.h"
#include "stand.h"
#include "string.h"
#include <stdint.h>

typedef struct {
    uint32_t text_buffer_size;
    uint32_t f_len;
    uint32_t f_pixel_length;
    uint32_t cur_x;
    uint32_t cur_y;
    uint32_t ceil_y;
    uint32_t max_y;
    uint32_t max_x;
    uint32_t buffer_pos;
} textarea_obj_t;

static bool control_pressed = false;

static int save_file(int fd, char *buffer) {
    return fwrite(fd, buffer, true);
}

int open_for_edit(int fd, int region_id) {

    textarea_obj_t ta_obj;
    memset(&ta_obj, 0, sizeof(ta_obj));

    gfx_region_t *text_area_req = gfx_regions[region_id];

    ta_obj.cur_x                = text_area_req->cursor_x;
    ta_obj.cur_y                = text_area_req->cursor_y;
    ta_obj.ceil_y               = ta_obj.cur_y;
    ta_obj.max_x                = text_area_req->width;
    ta_obj.max_y                = text_area_req->height;

    int x_over                  = text_area_req->width % FONT_WIDTH;
    int y_over                  = text_area_req->height % FONT_HEIGHT;

    ta_obj.max_x -= x_over;

    ta_obj.text_buffer_size = ta_obj.max_x * (text_area_req->height - y_over);

    LOG("X_OVER: %d, Y_OVER: %d\n", x_over, y_over);

    char *file = (char *)malloc(ta_obj.text_buffer_size + 1);
    if (file == NULL) {
        return STATUS_ERROR;
    }
    file[ta_obj.text_buffer_size] = '\0';

    if (fd != -1) {

        if (fread(fd, file, ta_obj.text_buffer_size) == STATUS_ERROR) {
            return STATUS_ERROR;
        }
        ta_obj.f_len          = strnlen(file, ta_obj.text_buffer_size);
        ta_obj.f_pixel_length = ta_obj.f_len * FONT_WIDTH;
        ta_obj.ceil_y += ta_obj.f_pixel_length < ta_obj.max_x ? 0 : (ta_obj.f_pixel_length / ta_obj.max_x) * FONT_HEIGHT;
    }

    print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file);
    LOG("Current x: %d\n", ta_obj.cur_x);
    LOG("Current y: %d\n", ta_obj.cur_y);
    LOG("Current max_x: %d\n", ta_obj.max_x);
    LOG("Current max_y: %d\n", ta_obj.max_y);
    LOG("Current ceil_y: %d\n", ta_obj.ceil_y);
    LOG("Current f_len: %d\n", ta_obj.f_len);
    LOG("Current f_len in pixels: %d\n", ta_obj.f_pixel_length);

    LOG("File length over x: %d\n", ta_obj.f_pixel_length < ta_obj.max_x ? 0 : ta_obj.f_pixel_length / ta_obj.max_x);

    char key_stroke;
    while (1) {
        LOG("BUFFER_POS: %d & %c\n", ta_obj.buffer_pos, file[ta_obj.buffer_pos]);

        gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, COLOR_DEEP_BLUE);
        scan(&key_stroke);
        gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, text_area_req->bg_color);

        if (ta_obj.buffer_pos < ta_obj.text_buffer_size) {
            char file_char[2] = {file[ta_obj.buffer_pos], '\0'};
            print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file_char);
        }

        switch (key_stroke) {
        case KEY_DOWN:
            if (ta_obj.cur_y < ta_obj.ceil_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.buffer_pos += (text_area_req->width / FONT_WIDTH);
            }
            break;
        case KEY_UP:
            if (ta_obj.cur_y > text_area_req->cursor_y) {
                ta_obj.cur_y -= FONT_HEIGHT;
                ta_obj.buffer_pos -= (text_area_req->width / FONT_WIDTH);
            }
            break;
        case KEY_LEFT:
            if (ta_obj.cur_x > text_area_req->cursor_x) {
                ta_obj.cur_x -= FONT_WIDTH;
                ta_obj.buffer_pos--;
            }
            break;
        case KEY_RIGHT:
            if (ta_obj.buffer_pos < ta_obj.f_len) {
                ta_obj.cur_x += FONT_WIDTH;
                ta_obj.buffer_pos++;
            }
            break;
        case '\n':
            if (ta_obj.cur_y += FONT_HEIGHT <= ta_obj.max_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.cur_x = text_area_req->cursor_x;
                ta_obj.buffer_pos += (text_area_req->width / FONT_WIDTH);
            }
            break;
        case KEY_CTRL:
            control_pressed = true;
            break;

        case '\b':
            if (ta_obj.cur_x > text_area_req->cursor_x) {
                gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, text_area_req->bg_color);
                print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, " ");
                file[ta_obj.buffer_pos] = ' ';
                ta_obj.cur_x -= FONT_WIDTH;
            }
            break;

        default: {

            if (control_pressed && key_stroke == 's') {
                control_pressed = false;
                return save_file(fd, file);
            }

            if (ta_obj.buffer_pos > ta_obj.text_buffer_size) {
                break;
            }

            file[ta_obj.buffer_pos] = key_stroke;
            char file_char[1]       = {file[ta_obj.buffer_pos]};
            if (ta_obj.cur_x + FONT_WIDTH > ta_obj.max_x && ta_obj.cur_y <= ta_obj.max_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.ceil_y += FONT_HEIGHT;
                ta_obj.cur_x = text_area_req->cursor_x;
                print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file_char);
            } else {
                print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file_char);
                ta_obj.cur_x += FONT_WIDTH;
            }
            ta_obj.f_len++;
            ta_obj.buffer_pos++;
            break;
        }
        }
    }

    return STATUS_OK;
}
