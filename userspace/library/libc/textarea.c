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
    char *file;
    int file_position;
    gfx_region_t *region;
    int cell_count;
    int f_len;
    int column;
    int row;
    int row_ceil;
    int column_ceil;
} editor_t;

static bool control_pressed = false;

static void advance_column(editor_t *editor) {
    if (editor->file_position >= editor->cell_count) {
        return;
    }

    editor->column += FONT_WIDTH;
    editor->file_position++;

    if (editor->column >= editor->column_ceil) {
        editor->row += FONT_HEIGHT;
        editor->column = editor->region->cursor_x;
    }

    if (editor->row >= editor->row_ceil) {
        editor->row = editor->row_ceil - FONT_HEIGHT;
        scroll_down(editor->region);
    }
}

static void regress_column(editor_t *editor) {
    if (editor->file_position <= 0) {
        return;
    }
    if (editor->column <= (int)editor->region->cursor_x &&
        editor->row <= (int)editor->region->cursor_y) {
        return;
    }

    editor->column -= FONT_WIDTH;
    editor->file_position--;

    if (editor->column < (int)editor->region->cursor_x) {
        if (editor->row > (int)editor->region->cursor_y) {
            editor->row -= FONT_HEIGHT;
        }
        int cols       = editor->column_ceil / FONT_WIDTH;
        editor->column = editor->region->cursor_x + (cols - 1) * FONT_WIDTH;
        if (editor->column >= editor->column_ceil) {
            editor->column = editor->column_ceil - FONT_WIDTH;
        }
    }
}

static void backspace(editor_t *editor) {

    regress_column(editor);
    editor->file[editor->file_position] = ' ';
    editor->file[editor->f_len - 1]     = ' ';
    int old_pos                         = editor->file_position;
    print_at(editor->region->id, editor->region->cursor_x, editor->region->cursor_y, editor->file);
    memmove(&editor->file[old_pos], &editor->file[old_pos + 1], editor->f_len);

    editor->f_len--;
    editor->file[editor->f_len] = '\0';
    print_at(editor->region->id, editor->region->cursor_x, editor->region->cursor_y, editor->file);
}

static void enter(editor_t *editor) {

    if (editor->row + FONT_HEIGHT > editor->row_ceil) {
        scroll_down(editor->region);
    }

    int max_column_cells = (editor->column_ceil) / FONT_WIDTH;
    // LOG("Maximum cells on column: %d\n", max_column_cells);

    char *temp_buf       = (char *)malloc(editor->f_len + 1);

    if (temp_buf == NULL) {
        return;
    }

    memcpy(temp_buf, editor->file + editor->file_position, editor->f_len);
    temp_buf[editor->f_len] = '\0';

    for (int i = editor->column / FONT_WIDTH; i < max_column_cells; i++) {
        editor->file[editor->file_position] = ' ';
        advance_column(editor);
        if (editor->file_position > editor->f_len) {
            editor->f_len = editor->file_position;
        }
    }

    for (int i = 0; i < strlen(temp_buf); i++) {
        editor->file[editor->file_position] = temp_buf[i];
        advance_column(editor);
        if (editor->file_position > editor->f_len) {
            editor->f_len = editor->file_position;
        }
    }

    // LOG("leftover buffer %s\n", temp_buf);
    // LOG("File %s\n", editor->file);
    // LOG("file len: %d\n", editor->f_len);
    // LOG("New pos: %d\n", editor->file_position);
    free(temp_buf);
    print_at(editor->region->id, editor->region->cursor_x, editor->region->cursor_y, editor->file);
}

static int handle_spec_keys(editor_t *editor, char key) {
    int cols = editor->column_ceil / FONT_WIDTH;
    if (cols <= 0) {
        cols = 1;
    }

    switch (key) {
    case KEY_UP:
        if (editor->file_position >= cols && editor->row - FONT_HEIGHT >= (int)editor->region->cursor_y) {
            editor->row -= FONT_HEIGHT;
            editor->file_position -= cols;
            LOG("KEY_UP file_pos now: %d\n", editor->file_position);
        }
        break;
    case KEY_DOWN:
        if (editor->file_position + cols <= editor->f_len &&
            editor->file_position + cols < editor->cell_count &&
            editor->row + FONT_HEIGHT < editor->row_ceil) {
            editor->row += FONT_HEIGHT;
            editor->file_position += cols;
            LOG("KEY_DOWN file_pos now: %d\n", editor->file_position);
        }
        break;
    case KEY_LEFT:
        regress_column(editor);
        LOG("KEY_LEFT file_pos now: %d\n", editor->file_position);
        break;
    case KEY_RIGHT:
        if (editor->file_position < editor->f_len) {
            advance_column(editor);
            LOG("KEY_RIGHT file_pos now: %d\n", editor->file_position);
        }
        break;
    case KEY_CTRL:
        control_pressed = !control_pressed;
        break;
    case '\b':
        if (editor->file_position > 0) {
            backspace(editor);
        }
        break;
    case '\n': {
        enter(editor);
        break;
    }
    default:
        return STATUS_ERROR;
    }

    return STATUS_OK;
}

static int edit_loop(editor_t *editor) {

    char c;

    while (1) {

        gfx_fill_rect(editor->column, editor->row, FONT_WIDTH, FONT_HEIGHT, editor->region->fg_color);
        scan(&c);
        gfx_fill_rect(editor->column, editor->row, FONT_WIDTH, FONT_HEIGHT, editor->region->bg_color);

        if (editor->file_position < editor->cell_count) {
            char file_char[2] = {editor->file[editor->file_position], '\0'};
            print_at(editor->region->id, editor->column, editor->row, file_char);
        }

        if (handle_spec_keys(editor, c) == STATUS_OK) {
            continue;
        }

        if (control_pressed && c == 's') {
            control_pressed = !control_pressed;
            break;
        }

        if (control_pressed && c == 'c') {
            control_pressed = !control_pressed;
            return STATUS_ERROR;
        }

        char str[2] = {c, '\0'};
        print_at(editor->region->id, editor->column, editor->row, str);
        editor->file[editor->file_position] = c;
        advance_column(editor);

        if (editor->file_position > editor->f_len) {
            editor->f_len = editor->file_position;
        }
    }

    return STATUS_OK;
}

int open_for_edit(int fd, int region_id) {
    if (region_id < 0 || region_id >= MAX_REGIONS || gfx_regions[region_id] == NULL) {
        return STATUS_ERROR;
    }

    editor_t ed;
    memset(&ed, 0, sizeof(ed));

    gfx_region_t *entry = gfx_regions[region_id];
    int columns         = (entry->width - entry->width % FONT_WIDTH) / FONT_WIDTH;
    int rows            = (entry->height - entry->height % FONT_HEIGHT) / FONT_HEIGHT;

    LOG("Region width: %d and height: %d\n", entry->width, entry->height);
    LOG("Region can fit %d columns and %d rows\n", columns, rows);

    if (columns <= 0 || rows <= 0) {
        return STATUS_ERROR;
    }

    ed.region      = entry;
    ed.column      = entry->cursor_x;
    ed.row         = entry->cursor_y;
    ed.column_ceil = columns * FONT_WIDTH;
    ed.row_ceil    = rows * FONT_HEIGHT;
    ed.cell_count  = columns * rows;

    char *buf      = malloc((size_t)ed.cell_count + 1);
    if (buf == NULL) {
        return STATUS_ERROR;
    }

    int bytes_read = fread(fd, buf, ed.cell_count);
    if (bytes_read < 0) {
        free(buf);
        return STATUS_ERROR;
    }
    if (bytes_read > ed.cell_count) {
        bytes_read = ed.cell_count;
    }
    buf[bytes_read]  = '\0';

    ed.file          = buf;
    ed.f_len         = strlen(ed.file);
    ed.file_position = 0;

    LOG("Current column: %d\n", ed.column);
    LOG("Current row: %d\n", ed.row);
    LOG("Current column_ceil: %d\n", ed.column_ceil);
    LOG("Current row_ceil: %d\n", ed.row_ceil);
    LOG("Current f_len: %d\n", ed.f_len);

    print_at(region_id, ed.column, ed.row, ed.file);

    if (edit_loop(&ed) == STATUS_OK) {
        if (ed.file != NULL && ed.f_len > 0) {
            fwrite(fd, ed.file, ed.f_len);
        }
    }

    free(ed.file);
    return STATUS_OK;
}
