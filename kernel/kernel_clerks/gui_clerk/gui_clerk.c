#include "gui_clerk.h"
#include "blankie.h"
#include "boot_info.h"
#include "config.h"
#include "cpu.h"
#include "fb.h"
#include "hail_mary.h"
#include "klog.h"
#include "kmalloc.h"
#include "kstring.h"
#include "ledger.h"
#include "paging.h"
#include "sched.h"
#include "shared.h"
#include "taavi.h"
#include "task.h"
#include "vmm.h"
#if defined(__i686__)
#include "mm.h"
#endif
#include <stdint.h>

/**
 * Gui_task
 * Design & Implementation:
 * @author: A.H, 2026
 */

static uint32_t bg_color       = 0;
static int hail_mary_act_count = 0;
static pixels_t *program_windows[MAX_TASKS];

/**
 * copy_pixels
 * @dir: Directory where the pixels are located.
 * @dst: Copy the pixels to here.
 * @virt: starting virtual address for the pixels
 * @len: lenght of the copy.
 *
 * Description:
 * This function copies chunks of the pixels from given directory so that they can be copied to
 * framebuffer address. First it calculates size of copy area, after that we calcualte the chunk
 * that will be copied. At max one whole page can be copied or if the copy area is longer than given
 * length then just copy that. After calculations we can use vmm_get_phys to get the physical
 * address. Then if the address is valid we can copy it to dst buffer.
 *
 * Context: Because pixel buffers are not any more in kernel heap but in tasks page directory we
 * have to locate pixels from the tasks page directory.
 * Return: STATUS_OK || STATUS_ERROR.
 */
static int copy_from_task(page_directory_t *dir, uint32_t *dst, uintptr_t virt, uint32_t len) {
    uint8_t *temp_dst = (uint8_t *)dst;

    while (len > 0) {
        // DEBUG_GUI_TASK("[GUI_TASK][COPY_FROM_USER]: Len: %d\n", len);
        // DEBUG_GUI_TASK("[GUI_TASK][COPY_FROM_USER]: Virt: 0x%x\n", virt);
        uintptr_t top  = virt & (PAGE_SIZE - 1);
        // DEBUG_GUI_TASK("[GUI_TASK][COPY_FROM_USER]: top: 0x%x\n", top);
        uint32_t chunk = PAGE_SIZE - top;
        // DEBUG_GUI_TASK("[GUI_TASK][COPY_FROM_USER]: Chunk: %d\n", chunk);
        if (chunk > len) {
            chunk = len;
        }

        uintptr_t phys = vmm_get_phys(dir, virt - top);
        // DEBUG_GUI_TASK("[GUI_TASK][COPY_FROM_USER]: Phys: 0%x\n", phys);
        if (phys == INVALID_PHYSICAL_PAGE) {
            return STATUS_ERROR;
        }

        memcpy(temp_dst, (uint8_t *)phys_to_virt(phys) + top, chunk);

        temp_dst += chunk;
        virt += chunk;
        len -= chunk;
    }
    return STATUS_OK;
}

static int copy_pixels_to_screen(pixels_t *entry) {
    if (entry == NULL || entry->owner == NULL) {
        return STATUS_ERROR;
    }

    for (uint32_t row = 0; row < entry->height; row++) {
        if (copy_from_task(entry->owner->page_dir,
                           (uint32_t *)fb.virt_addr + (entry->screen_y + row) * (fb.pitch / 4) + entry->screen_x, // dst
                           entry->owner->pixaddr + row * entry->width * 4,                                        // src
                           entry->width * 4) == STATUS_ERROR) {                                                   // len
            return STATUS_ERROR;
        }
    }
    // DEBUG_GUI_TASK("[SCHEDULER][SWITCH]: Core %d updated window at tick count: %d\n", this_core()->processor_id, this_core()->ticks);
    return STATUS_OK;
}
static int gui_flush_pixels() {

    for (int i = 0; i < MAX_TASKS; i++) {
        pixels_t *window = program_windows[i];
        if (window != NULL && window->owner->state != TASK_DEAD && window->owner->state != TASK_SLEEPING) {

            // DEBUG_GUI_TASK("[GUI_TASK][FLUSH]: %s last update %d and interval %d\n", window->owner->name, window->last_updated, window->update_interval);
            if (++window->last_updated == window->update_interval) {
                // DEBUG_GUI_TASK("[GUI][FLUSH]: Dirty buffer found\n");
                copy_pixels_to_screen(window);
                window->last_updated = 0;
            }
        }
    }

    return STATUS_OK;
}

/**
 * gui_delete_window - Used when task is killed, regardless if it has a window or not.
 * @param target_pid: window entry owner pid
 *
 * Description:
 * Function searches from the program_windows array the correct entry and frees the allocated memory
 * aswell as clears the drawn pixels from the screen where the app used to be.
 *
 * Return: If successful return STATUS_OK || if unsuccessful return STATUS_ERROR.
 */
static int gui_delete_window(request_table *req) {
    DEBUG_GUI_TASK("[GUI_TASK][DELETE_WINDOW]: Deleting %d window\n", req->caller_pid);

    for (int i = 0; i < MAX_TASKS; i++) {
        if (program_windows[i] != NULL && program_windows[i]->owner->pid == req->caller_pid) {
            DEBUG_GUI_TASK("[GUI_TASK][DELETE_WINDOW]: Target found at: %d\n", i);
            pixels_t *entry = program_windows[i];

            if (entry->owner->pid != doc_clerk_pid &&
                fb_fill_rect((uint32_t *)fb.virt_addr, entry->screen_x, entry->screen_y, entry->width,
                             entry->height, fb.width, fb.height, bg_color) == STATUS_ERROR) {
                return STATUS_ERROR;
            }

            task_t *target = task_get(req->caller_pid);
            if (req->request_type == DELETE && target != NULL && target->state != TASK_DEAD) {
                if (vmm_free(entry->owner->page_dir, entry->owner->pixaddr, entry->pixel_size) == STATUS_ERROR) {
                    ERROR("[GUI_TASK][DELETE_WINDOW]: Failed to unallocate pixels\n");
                }
            }

            kfree(entry);
            program_windows[i] = NULL;

            DEBUG_GUI_TASK("[GUI_TASK][DELETE_WINDOW]: deletion succesfull\n");
            return STATUS_OK;
        }
    }

    DEBUG_GUI_TASK("[GUI_TASK][DELETE_WINDOW]: No window found with given %d\n", req->caller_pid);
    return STATUS_ERROR;
}

/**
 * gui_create_window_entry - used if a task wishes to create a window to screen.
 * @param req: hold metadata of the made reguest.
 *
 * Description:
 * Function searches for an empty slot from the program_windows. If found it allocates new entry
 * then it floods the entry info from the given parameters as well as allocate the pixel buffer
 * that is calculated by the needed size of width * height * 4
 * After entry is complete it uses entry program_window index as direct index to compositor array.
 * Add the entry as pointer to compositor array and the x and y coordinates.
 *
 * Return: If successful return STATUS_OK || if unsuccessful return STATUS_ERROR.
 */
static int gui_create_window_entry(request_table *req) {

    DEBUG_GUI_TASK("[GUI_TASK][CREATE_WINDOW]: Trying to initialize a window\n");
    if (req == NULL) {
        return STATUS_ERROR;
    }

    if (req->width > fb.width || req->height > fb.height ||
        req->x >= fb.width || req->y >= fb.height || req->x + req->width > fb.width ||
        req->y + req->height > fb.height || req->width == 0 || req->height == 0) {
        DEBUG_GUI_TASK("[GUI_TASK][CREATE_WINDOW]: Invalid window dimensions\n");
        return STATUS_ERROR;
    }

    int slot = -1;

    for (int i = 0; i < MAX_TASKS; i++) {
        if (program_windows[i] == NULL) {
            slot = i;
            break;
        }
    }

    if (slot == -1) {
        ERROR("[GUI_TASK][CREATE_WINDOW]: There was no space on the window table\n");
        req->struct_key = STATUS_ERROR;
        return STATUS_ERROR;
    }

    pixels_t *entry = (pixels_t *)kmalloc(sizeof(pixels_t));

    if (entry == NULL) {
        ERROR("[GUI_TASK][CREATE_WINDOW]: Reserving memory for the window table failed. Aborting\n");
        req->struct_key = STATUS_ERROR;
        return STATUS_ERROR;
    }

    task_t *caller = task_get(req->caller_pid);

    if (caller == NULL) {
        req->struct_key = STATUS_ERROR;
        kfree(entry);
        return STATUS_ERROR;
    }

    DEBUG_GUI_TASK("[GUI_TASK][CREATE_WINDOW]: Slot and memory allocated, setting values\n");
    entry->owner           = caller;
    entry->width           = req->width;
    entry->height          = req->height;
    entry->screen_x        = req->x;
    entry->screen_y        = req->y;
    entry->last_updated    = 0;
    entry->update_interval = 1;

    uint32_t pixels_size   = entry->width * entry->height * 4;
    pixels_size            = (pixels_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

    if (vmm_alloc(caller->page_dir, caller->pixaddr, pixels_size, PAGE_USER_RW) == STATUS_ERROR) {
        ERROR("[GUI_TASK][CREATE_WINDOW]: Failed to allocate space for tasks pixels\n");
        kfree(entry);
        req->struct_key = STATUS_ERROR;
        return STATUS_ERROR;
    }

    entry->pixel_size     = pixels_size;
    program_windows[slot] = entry;

    DEBUG_GUI_TASK("[GUI_TASK][CREATE_WINDOW]: Window created to table index: %d\n", slot);
    req->struct_key = slot;
    return STATUS_OK;
}

static int gui_resize_window(request_table *req) {

    pixels_t *entry = program_windows[req->struct_key];

    if (entry == NULL || entry->pixel_size == 0) {
        return STATUS_ERROR;
    }

    if (entry->owner->pid != req->caller_pid) {
        ERROR("[GUI_TASK] Caller tried to access somebody elses window.\n");
        return STATUS_ERROR;
    }

    if (req->width > fb.width || req->height > fb.height || (entry->screen_x + req->width) > fb.width ||
        (entry->screen_y + req->height) > fb.height) {
        DEBUG_GUI_TASK("[GUI_TASK][RESIZE]: Invalid window dimensions\n");
        return STATUS_ERROR;
    }

    uint32_t new_pixels_size = req->width * req->height * 4;
    new_pixels_size          = (new_pixels_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

    if (vmm_free(entry->owner->page_dir, entry->owner->pixaddr, entry->pixel_size) == STATUS_ERROR) {
        ERROR("[GUI_TASK][RESIZE]: Failed to unallocate pixel frames\n");
        return STATUS_ERROR;
    }

    if (vmm_alloc(entry->owner->page_dir, entry->owner->pixaddr, new_pixels_size, PAGE_USER_RW) == STATUS_ERROR) {
        ERROR("[GUI_TASK][RESIZE]: Failed to allocate new frames for caller\n");
        return STATUS_ERROR;
    }

    if (entry->owner->pid != doc_clerk_pid && fb_fill_rect((uint32_t *)fb.virt_addr, entry->screen_x, entry->screen_y, entry->width,
                                                           entry->height, fb.width, fb.height, bg_color) == STATUS_ERROR) {
        return STATUS_ERROR;
    }

    entry->pixel_size = new_pixels_size;
    entry->width      = req->width;
    entry->height     = req->height;

    return copy_pixels_to_screen(entry);
}

static int gui_move_window(const request_table *req) {
    pixels_t *entry = program_windows[req->struct_key];

    if (entry == NULL || entry->pixel_size == 0) {
        return STATUS_ERROR;
    }

    if (entry->owner->pid != req->caller_pid) {
        ERROR("[GUI_TASK] Caller tried to access somebody elses window.\n");
        return STATUS_ERROR;
    }

    if (req->x >= fb.width || req->y >= fb.height || (entry->width + req->x) > fb.width ||
        (entry->height + req->y) > fb.height) {
        DEBUG_SYSCALL("[SYS_WI][MOVE]: Invalid window dimensions\n");
        return STATUS_ERROR;
    }

    if (entry->owner->pid != doc_clerk_pid && fb_fill_rect((uint32_t *)fb.virt_addr, entry->screen_x, entry->screen_y, entry->width,
                                                           entry->height, fb.width, fb.height, bg_color) == STATUS_ERROR) {
        return STATUS_ERROR;
    }

    entry->screen_x = req->x;
    entry->screen_y = req->y;

    //  DEBUG_GUI_TASK("[GUI_TASK][MOVE]: successfully moved window\n");
    return copy_pixels_to_screen(entry);
}

/**
 * gui_set_window_update_rate - used to set at what rate the gui updates target window.
 * @reg: hold request metadata
 *
 * Description:
 * This function takes in the fps given from userspace and calculates how many ticks there has to be
 * between updating. First if the request fps or the milliseconds between 0x40 interrupt is 0 then the update
 * interval is every tick. Else we have to calculate how many frames per ms by dividing 1000 with
 * fps. Then we calculate the ticks that need to happen between updates. We can do taht by dividing
 * ms by two and adding it to frames per millisecond and divide that by the ms.
 *
 * Context: Why was it made, when to call it.
 * Return: STATUS_OK || STATUS_ERROR.
 */
int gui_set_window_update_rate(request_table *req) {
    pixels_t *entry = program_windows[req->struct_key];

    if (entry == NULL || req == NULL) {
        return STATUS_ERROR;
    }

    if (entry->owner->pid != req->caller_pid) {
        ERROR("[GUI_TASK] Caller tried to access somebody elses window.\n");
        return STATUS_ERROR;
    }

    DEBUG_GUI_TASK("[GUI_TASK][SET_FPS]: Requested fps: %d\n", req->fps);
    uint32_t ms = this_core()->core_interrupt_interval;
    if (req->fps == 0 || ms == 0) {
        entry->update_interval = 1;
    } else {
        uint32_t fpms          = 1000 / req->fps;
        uint32_t ticks         = (fpms + (ms / 2)) / ms;

        entry->update_interval = ticks == 0 ? 1 : ticks;
    }

    DEBUG_GUI_TASK("[GUI_TASK][SET_FPS]: Update interval for task %s is %d ticks\n", entry->owner->name, entry->update_interval);

    return STATUS_OK;
}

static void gui_handle_request(request_table *req) {
    task_t *gui_task = task_get(gui_clerk_pid);

    if (gui_task == NULL || req == NULL)
        return;

    switch (req->request_type) {
    case CREATE:
        req->status = (gui_create_window_entry(req) == STATUS_OK) ? COMPLETE : FAILED;
        break;
    case RESIZE:
        req->status = (gui_resize_window(req) == STATUS_OK) ? COMPLETE : FAILED;
        break;
    case MOVE:
        req->status = (gui_move_window(req) == STATUS_OK) ? COMPLETE : FAILED;
        break;
    case FREE:
    case DELETE:
        req->status = (gui_delete_window(req) == STATUS_OK) ? COMPLETE : FAILED;
        break;
    case FPS:
        req->status = (gui_set_window_update_rate(req) == STATUS_OK) ? COMPLETE : FAILED;
        break;
    default:
        req->status = FAILED;
        break;
    }
    gui_task->priority = PRIORITY_NORMAL;

    if (req->wfr == false) {
        req->status = TERMINATED;
        return;
    }

    scheduler_wake_task(req->caller_pid);
}

void gui_task_loop() {
    while (1) {
        gui_flush_pixels();

        request_table *req = ledger_fetch_next_req(gui_clerk_pid);
        if (req != NULL) {
            if (req->status == PENDING || req->status == IN_PROGRESS) {
                gui_handle_request(req);
            }
        }

        blankie_activate(gui_clerk_pid);
    }
}

static void gui_recovery() {
    ERROR("\n[GUI_TASK][RECOVERY]: activated %d times\n", hail_mary_act_count);

    hail_mary_act_count++;
    ledger_check_request(gui_clerk_pid);
    blankie_activate(gui_clerk_pid);
}

void gui_init(const task_t *gui_task) {
    DEBUG_GUI_TASK("[GUI_TASK][INIT]: Initializing GUI\n");
#if defined(__x86_64__)
    blankie_register(gui_clerk_pid, gui_task->context.rip, gui_task->kernel_stack);
#else
    blankie_register(gui_clerk_pid, gui_task->context.eip, gui_task->kernel_stack);
#endif
    register_hail_mary_function(gui_clerk_pid, gui_recovery);
    bg_color = COLOR_DARKER_GREEN;

    DEBUG_GUI_TASK("[GUI_TASK][INIT]: Initializing program windows\n");
    memset(program_windows, 0, sizeof(program_windows));

    DEBUG_GUI_TASK("[GUI_TASK][INIT]: Creating main screen\n");
    fb_clear((uint32_t *)fb.virt_addr, fb.width, fb.height, bg_color);

    int y = 5;
    int x = fb.width - 133;

    for (int row = 0; row < 32; row++) {
        for (int col = 0; col < 32; col++) {
            if (taavi[row][col] != TRANSPARENT) {
                fb_fill_rect((uint32_t *)fb.virt_addr,
                             x + col * 4, y + row * 4,
                             4, 4,
                             fb.width, fb.height,
                             taavi[row][col]);
            }
        }
    }

    DEBUG_GUI_TASK("[GUI_TASK][INIT]: Screen succesfully initialized\n");
}
