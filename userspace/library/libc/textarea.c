#include "textarea.h"
#include "font.h"
#include "log.h"
#include "malloc.h"
#include "render.h"
#include "shared.h"
#include "stand.h"
#include "string.h"
#include <stdint.h>
#include <sys/types.h>

#define FILE_BUFFER_SIZE 1024

typedef struct {
    uint32_t original_buf_len;
    uint32_t current_buf_len;
    uint32_t cur_x;
    uint32_t cur_y;
    uint32_t max_y;
    uint32_t max_x;
    uint32_t buffer_pos;
} textarea_obj_t;

int open_for_edit(int fd, int region_id) {

    textarea_obj_t ta_obj;
    memset(&ta_obj, 0, sizeof(ta_obj));

    gfx_region_t *text_area_req = gfx_regions[region_id];

    ta_obj.cur_x                = text_area_req->cursor_x;
    ta_obj.cur_y                = text_area_req->cursor_y;
    ta_obj.max_x                = text_area_req->width;
    ta_obj.max_y                = text_area_req->height;

    char *file                  = NULL;
    if (fd != -1) {
        file = (char *)malloc(FILE_BUFFER_SIZE);
        if (file == NULL) {
            return STATUS_ERROR;
        }

        memset(file, 0, FILE_BUFFER_SIZE);

        int bytes_read = fread(fd, file, FILE_BUFFER_SIZE);

        if (bytes_read == STATUS_ERROR) {
            return STATUS_ERROR;
        }
        ta_obj.original_buf_len = strlen(file);
        ta_obj.current_buf_len  = ta_obj.original_buf_len;
    }

    LOG("Starting x: %d\n", ta_obj.cur_x);
    LOG("Starting max_x: %d\n", ta_obj.max_x);
    LOG("Starting y: %d\n", ta_obj.cur_y);
    LOG("Starting max_y: %d\n", ta_obj.max_y);
    print_to_region(region_id, file);

    char key_stroke;
    while (1) {

        gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, COLOR_BLUE);

        scan(&key_stroke);

        gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, text_area_req->bg_color);

        if (ta_obj.buffer_pos < FILE_BUFFER_SIZE) {
            LOG("Buffer position %d\n", ta_obj.buffer_pos);
            char file_char[2] = {file[ta_obj.buffer_pos], '\0'};
            print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file_char);
        }

        switch (key_stroke) {
        case KEY_DOWN:
            if (ta_obj.cur_y <= ta_obj.max_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.buffer_pos += (text_area_req->width / FONT_WIDTH);
            }
            break;
        case KEY_UP:
            if (ta_obj.cur_y >= text_area_req->cursor_y) {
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
            if (ta_obj.cur_x + FONT_WIDTH < ta_obj.max_x) {
                ta_obj.cur_x += FONT_WIDTH;
                ta_obj.buffer_pos++;
            }
            break;
        case '\n':
            if (ta_obj.cur_y += FONT_HEIGHT <= ta_obj.max_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.cur_x = text_area_req->cursor_x;
            }
            break;

        case '\b':
            if (ta_obj.cur_x > text_area_req->cursor_x) {
                gfx_fill_rect(ta_obj.cur_x, ta_obj.cur_y, FONT_WIDTH, FONT_HEIGHT, text_area_req->bg_color);
                print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, " ");
                ta_obj.cur_x -= FONT_WIDTH;
                ta_obj.buffer_pos--;
            }
            break;

        default: {
            file[ta_obj.buffer_pos] = key_stroke;

            if (ta_obj.buffer_pos < FILE_BUFFER_SIZE) {
                char file_char[2] = {file[ta_obj.buffer_pos], '\0'};
                print_at(region_id, ta_obj.cur_x, ta_obj.cur_y, file_char);
            }

            if (ta_obj.cur_x + FONT_WIDTH > ta_obj.max_x && ta_obj.cur_y <= ta_obj.max_y) {
                ta_obj.cur_y += FONT_HEIGHT;
                ta_obj.cur_x = text_area_req->cursor_x;
            } else {
                ta_obj.cur_x += FONT_WIDTH;
            }

            break;
        }
        }
    }

    return STATUS_OK;
}
