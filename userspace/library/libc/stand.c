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

#define MAX_SEGMENT_LEN 64
#define forward 0
#define backward -1
#define MAX_PATH_LEN 128

static int format_dirents(char *dirents, int dirents_size) {
    if (dirents_size <= 0 || dirents == NULL) {
        LOG("Dirents not found\n");
        return STATUS_OK;
    }

    for (int i = 0; i < dirents_size; i++) {

        if (dirents[i] == '\0') {
            break;
        }

        if (dirents[i] == ' ') {
            dirents[i] = '.';
            i++;
            int amount_of_spaces = 0;
            bool has_extension   = false;
            int j                = i;
            for (j = i; j < dirents_size; j++) {
                if (dirents[j] == '\0' || dirents[j] == '\n') {
                    break;
                }

                if (dirents[j] == ' ') {
                    amount_of_spaces++;
                }

                if (dirents[j] != ' ') {
                    has_extension = true;
                    break;
                }
            }

            if (has_extension == false) {
                dirents[i - 1] = ' ';
                continue;
            }

            if (amount_of_spaces == 0) {
                continue;
            }

            for (j = i; j < dirents_size; j++) {
                if (dirents[j] == '\0') {
                    break;
                }
                dirents[j] = dirents[j + amount_of_spaces];
            }
        }
    }

    return strlen(dirents);
}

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

    memcpy(directory_name, params->buf, strlen(params->buf));
    directory_name[strlen(params->buf)] = '\0';

    free(params);
    return STATUS_OK;
}

int list_dirents(dirent_info_t *out_dirents, uint32_t max_dirents) {

    char *buf[512]         = {0};
    fs_params_pack *params = fill_fs_pack(0, LIST, (const char *)buf, 512, O_RDONLY, true);

    if (params == NULL) {
        return STATUS_ERROR;
    }

    int buffer_size = sys_fs(params);
    uint32_t slot   = 0;

    if (buffer_size <= 0) {
        LOG("Failed to read directory entries\n");
        free(params);
        return STATUS_ERROR;
    }

    params->buf[buffer_size] = '\0';
    int line_start           = 0;

    for (int i = 0; i <= buffer_size && slot < max_dirents; i++) {
        if (params->buf[i] == '\n' || params->buf[i] == '\0') {
            if (i > line_start) {
                params->buf[i] = '\0';

                memset(&out_dirents[slot], 0, sizeof(dirent_info_t));

                char *segment_start = &params->buf[line_start];

                for (int j = line_start; j <= i; j++) {
                    if (params->buf[j] == '/' || params->buf[j] == '\0') {
                        params->buf[j] = '\0';

                        while (*segment_start == ' ' || *segment_start == '\t') {
                            segment_start++;
                        }

                        if (*segment_start != '\0') {

                            if (str_starts_with(segment_start, "ID:") == 1) {
                                out_dirents[slot].type = (segment_start[3] == 'D') ? DIRECTORY : FILE;
                            }

                            if (str_starts_with(segment_start, "N:") == 1) {
                                char *name_src = segment_start + 2;

                                format_dirents(name_src, strlen(name_src));

                                int idx = 0;
                                while (idx != strlen(name_src)) {
                                    if (name_src[idx] != ' ') {
                                        out_dirents[slot].name[idx] = name_src[idx];
                                    }
                                    idx++;
                                }
                                out_dirents[slot].name[idx] = '\0';
                            }

                            if (str_starts_with(segment_start, "S:") == 1) {
                                char *size_src         = segment_start + 2;
                                out_dirents[slot].size = atoi(size_src);
                            }
                        }

                        segment_start = &params->buf[j + 1];
                    }
                }

                slot++;
            }
            line_start = i + 1;
        }
    }
    free(params);
    return slot;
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
