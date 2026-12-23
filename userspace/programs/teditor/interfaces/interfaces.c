#include "interfaces.h"
#include "font.h"
#include "log.h"
#include "malloc.h"
#include "op_sy.h"
#include "render.h"
#include "shared.h"
#include "stand.h"
#include "string.h"
#include "textarea.h"
#include "ui.h"
#include <stdbool.h>
#include <stdint.h>

#define MAX_DIRENTS 40
static int main_req_id = -1;
static gfx_region_t *options[MAX_DIRENTS];
static dirents_t dirents[MAX_DIRENTS];
static int option_count = 0;

static void free_buttons() {
    for (int i = 0; i <= option_count; i++) {
        if (options[i] != NULL) {
            delete_container(options[i]->id);
        }
    }
}

static unsigned char highlight_option_scan_for_next(int highligthed_option, uint32_t def_border_color) {
    char c;
    set_region_border_color(highligthed_option, COLOR_AMBER);
    show(highligthed_option);

    scan(&c);

    set_region_border_color(highligthed_option, def_border_color);
    show(highligthed_option);
    return c;
}

static void display_open_project() {

    reset_region(main_req_id);
    option_count      = 0;
    int dirents_added = list_dirents(dirents, 20);

    if (dirents_added <= 0) {
        terminate_program();
    }

    int advance_y = 100;

    for (int i = 0; i < dirents_added; i++) {
        int region_id = create_button(15 * FONT_WIDTH, 2 * FONT_HEIGHT,
                                      175, advance_y, (char *)dirents[i].name, NULL);

        if (region_id == STATUS_ERROR) {
            terminate_program();
        }

        options[i]   = gfx_regions[region_id];
        option_count = i;
        advance_y += 3 * FONT_HEIGHT;
        show(options[i]->id);
    }

    bool quit                 = false;
    int selected              = 0;
    uint32_t def_border_color = 0;

    while (1) {

        int highligthed_option = options[selected]->id;
        char c                 = highlight_option_scan_for_next(highligthed_option, def_border_color);

        switch (c) {
        case KEY_UP:
            if (selected > 0) {
                selected--;
                def_border_color = options[selected]->border_color;
            }
            break;
        case KEY_DOWN:
            if (selected < option_count) {
                selected++;
                def_border_color = options[selected]->border_color;
            }
            break;
        case 'q':
            quit = true;
            break;
        case '\n':
            if (dirents[selected].attributes == DIRECTORY) {
                change_directory((char *)dirents[selected].name, NULL);
                free_buttons();
                display_open_project(); // <-- RECURSION;
                return;
            }

            int fd = open((char *)dirents[selected].name, O_RDWR);

            if (fd == STATUS_ERROR) {
                LOG("Invalid file\n");
                quit = true;
                break;
            }

            reset_region(main_req_id);
            open_for_edit(fd, main_req_id);
            close(fd);
            quit = true;
            break;
        }

        if (quit) {
            change_directory("../", NULL);
            free_buttons();
            quit = false;
            return;
        }
    }
}

void display_main_view() {

    main_req_id = create_container(450, 430, 0, 21, COLOR_WHITE, COLOR_DARK_GRAY);
    int b_open  = create_button(100, 30, 175, 200, "Open file", display_open_project);
    int b_exit  = create_button(100, 30, 175, 240, "Exit", terminate_program);

    if (b_open == STATUS_ERROR || b_exit == STATUS_ERROR || main_req_id == STATUS_ERROR) {
        terminate_program();
    }

    uint32_t def_border_color = 0;
    bool should_reset         = true;
    int selected              = b_open;

    while (1) {

        if (should_reset) {
            reset_region(main_req_id);
            show(main_req_id);
            show(b_open);
            show(b_exit);
            should_reset = false;
        }

        char c = highlight_option_scan_for_next(selected, def_border_color);

        switch (c) {
        case KEY_UP:
            selected = b_open;
            break;
        case KEY_DOWN:
            selected = b_exit;
            break;
        case '\n':
            should_reset = true;
            button_press(selected);
            break;
        }
    }
}
