#include "op_sy.h"
#include "log.h"
#include "malloc.h"
#include "render.h"
#include "shared.h"
#include "stand.h"
#include "string.h"
#include "sys_calls.h"
#include "ui.h"
#include <stdint.h>

#define INIT_HEAP_SIZE (256 * PAGE_SIZE)

int get_ac_tasks(char *buf, int len) {
    if (buf == NULL) {
        return STATUS_ERROR;
    }

    fs_params_pack params;
    memset(&params, 0, sizeof(params));

    memcpy(buf, FS_T_VIRT_CODE, strlen(FS_T_VIRT_CODE));

    params.buf          = buf;
    params.opcode       = LIST;
    params.flags        = O_RDONLY;
    params.buffer_size  = strlen(FS_T_VIRT_CODE);
    params.wfr          = true;

    int read_size       = sys_fs(&params);

    int max_copy_length = read_size > len ? len : read_size;

    memcpy(buf, params.buf, max_copy_length);
    return max_copy_length;
}

int set_operator_task() {
    return sys_ioctl(SET_OPERATOR, 0, 0);
}

int ch_act_window(int target_pid) {
    return sys_ioctl(CH_ACT_W, target_pid, 0);
}

int exec(const char *filename) {
    return sys_exec(filename);
}

void terminate_program() {
    sys_exit();
}

int kill_task(uint32_t target_pid) {
    return sys_kill(target_pid);
}

int release_window() {
    delete_all_containers();
    gfx_release_regions_and_viewport();

    gui_params_pack params;
    memset(&params, 0, sizeof(params));
    params.opcode = DELETE;
    return sys_conwi(&params);
}

int __init_task() {
    uintptr_t heap_start = sys_sbrk(INIT_HEAP_SIZE);

    if (heap_start == 0) {
        LOG("Failed to initialize heap\n");
        return STATUS_ERROR;
    }

    LOG("Initializing malloc\n");
    malloc_init((void *)heap_start, INIT_HEAP_SIZE);

    LOG("Initializing GFX\n");
    return gfx_init();
}
