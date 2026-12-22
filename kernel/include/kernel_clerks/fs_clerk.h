#ifndef FS_TASK_H
#define FS_TASK_H

#include "config.h"
#include "fat32.h"
#include "ledger.h"
#include "task.h"
#include <stdint.h>

#define FS_INITIAL_DIRENT_CAP 10
#define FS_OPCODE_COUNT 30

typedef struct fd_entry_t {
    uint32_t owner_pid;
    uint32_t fd;
    uint32_t file_cluster;
    uint32_t dir_cluster;
    uint32_t size;
    uint32_t curr_offset;
    uint32_t flags;
    uint8_t attr;
} fd_entry_t;

typedef struct dir_traversal_t {
    uint32_t owner_pid;
    dirent_chain_t *dirents;
    uint32_t dirents_length;
    uint32_t dirents_cap;
} dir_traversal_t;

typedef struct tasks_dir_t {
    uint32_t pid;
    char name[TASK_NAME_LENGTH];
    uint8_t slot_used;
} tasks_dir_t;

typedef int (*fs_fn_t)(struct request_table *req);
void fs_init(const task_t *fs_task);
void fs_task_loop();

#endif
