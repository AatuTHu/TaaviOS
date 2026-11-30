#ifndef GUI_TASK_H
#define GUI_TASK_H

#include "task.h"
#include <stdint.h>

void gui_task_loop();
void gui_init(const task_t *gui_task);

typedef struct pixels_t {
    struct task_t *owner;
    uint32_t pixel_size;
    uint16_t width;
    uint16_t height;
    uint16_t screen_x;
    uint16_t screen_y;
    uint32_t update_interval;
    uint32_t last_updated;
} pixels_t;

#endif
