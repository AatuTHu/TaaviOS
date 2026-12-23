#include "stand.h"
#include "log.h"
#include "malloc.h"
#include "render.h"
#include "shared.h"
#include "string.h"
#include "sys_calls.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static fs_params_pack *fill_fs_pack(int fd, uint8_t opcode, const char *buf, uint32_t buffer_size, uint32_t flags, bool wfr) {
    fs_params_pack *params = (fs_params_pack *)malloc(sizeof(fs_params_pack));

    if (params == NULL) {
        LOG("Failed to allocate memory for params pack\n");
        return NULL;
    }

    params->fd          = fd;
    params->buf         = (char *)buf;
    params->opcode      = opcode;
    params->buffer_size = buffer_size;
    params->flags       = flags;
    params->wfr         = wfr;

    return params;
}

int change_directory(const char *path, char *directory_name) {

    fs_params_pack *params = fill_fs_pack(0, FIND, path, strlen(path), 0, true);

    if (params == NULL || sys_fs(params) == STATUS_ERROR) {
        return STATUS_ERROR;
    }

    if (directory_name != NULL) {
        directory_name                      = params->buf;
        directory_name[strlen(params->buf)] = '\0';
    }

    free(params);
    return STATUS_OK;
}

int list_dirents(dirents_t *out_dirents, uint32_t max_dirents) {

    fs_params_pack *params = fill_fs_pack(0, LIST, (const char *)out_dirents,
                                          max_dirents * sizeof(dirents_t), O_RDONLY, true);

    if (params == NULL) {
        LOG("Could not allocate params for list opcode\n");
        return STATUS_ERROR;
    }

    int buffer_size = sys_fs(params);

    if (buffer_size <= 0) {
        LOG("Failed to read directory entries\n");
        free(params);
        return STATUS_ERROR;
    }
    uint32_t array_entries = buffer_size / sizeof(dirents_t);
    uint32_t copy_count    = array_entries > max_dirents ? max_dirents : array_entries;

    free(params);
    return copy_count;
}

void print(const char *msg) {
    gfx_draw_text(PRIMARY_VIEWPORT_ID, msg, strlen(msg));
}

void print_at(uint32_t region_id, uint32_t x, uint32_t y, const char *msg) {
    gfx_draw_text_at(region_id, x, y, msg);
}

void print_to_region(uint32_t region_id, const char *msg) {
    gfx_draw_text_to_region(region_id, msg);
}

void error(const char *msg) {
    sys_write(2, msg, strlen(msg));
}

int scan(char *buf) {
    return sys_ioctl(READ, (uintptr_t)buf, 0);
}

int open(const char *path, uint32_t flags) {
    fs_params_pack *params = fill_fs_pack(0, OPEN, path, strlen(path), flags, true);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int res = sys_fs(params);
    free(params);

    return res;
}

int delete_file(const char *path) {

    fs_params_pack *params = fill_fs_pack(0, DELETE, path, strlen(path), 0, false);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int res = sys_fs(params);
    free(params);

    return res;
}

int close(uint32_t fd) {

    fs_params_pack *params = fill_fs_pack(fd, CLOSE, NULL, 0, 0, false);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int res = sys_fs(params);
    free(params);

    return res;
}

int fwrite(int fd, const char *msg, bool wfr) {

    fs_params_pack *params = fill_fs_pack(fd, WRITE, msg, strlen(msg), 0, wfr);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int res = sys_fs(params);
    free(params);

    return res;
}

int fread(int fd, char *buf, int buffer_size) {

    fs_params_pack *params = fill_fs_pack(fd, READ, buf, buffer_size, 0, true);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    sys_fs(params);
    int read_size = (int)params->buffer_size > buffer_size ? buffer_size : (int)params->buffer_size;

    memcpy(buf, params->buf, read_size);
    free(params);
    return read_size;
}

int mkdir(const char *path) {
    fs_params_pack *params = fill_fs_pack(0, CREATE, path, strlen(path), O_CREAT, true);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int res = sys_fs(params);
    free(params);

    return res;
}

void write(int fd, const char *msg) {
    sys_write(fd, msg, strlen(msg));
}

void idle(void) {
    sys_idle();
}

int get_pid() {
    return sys_getpid();
}
