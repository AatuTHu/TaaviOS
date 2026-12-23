#include "blankie.h"
#include "config.h"
#include "fat32.h"
#include "fs_clerk.h"
#include "hail_mary.h"
#include "klog.h"
#include "kmalloc.h"
#include "kstring.h"
#include "ledger.h"
#include "sched.h"
#include "shared.h"
#include "task.h"
#include <stdint.h>

/**
 * Fs_task
 * Design & Implementation:
 * @author: A.H, 2026
 */

static fs_fn_t fs_fn_table[FS_OPCODE_COUNT];
static fd_entry_t *fd_entry_table[MAX_FD_ENTRIES];
static dir_traversal_t *dir_map[MAX_TASKS];
static tasks_dir_t virt_tasks_dir[MAX_TASKS];

static int grow_raw_dirents_table(dir_traversal_t *entry, uint32_t needed) {
    if (needed <= entry->dirents_cap) {
        return STATUS_OK;
    }

    uint32_t new_cap = entry->dirents_cap == 0 ? FS_INITIAL_DIRENT_CAP : entry->dirents_cap;
    while (new_cap < needed) {
        new_cap *= 2;
    }

    raw_dirents_t *temp = krealloc(entry->dirents, new_cap * sizeof(*temp));
    if (temp == NULL) {
        ERROR("[FS_TASK][GROW_DIRENTS]: Was unable to realloc dirents for task: %d\n", entry->owner_pid);
        return STATUS_ERROR;
    }

    entry->dirents     = temp;
    entry->dirents_cap = new_cap;
    return STATUS_OK;
}

/**
 * initialize_traversal_mapper - Allocates and zeros a new directory traversal entry.
 * @param slot: output pointer receiving the allocated index in dir_map.
 *
 * Description:
 * Finds the first free slot in dir_map, allocates a dir_traversal_t structure on the heap,
 * zero initializes it, and stores the pointer in dir_map[*slot].
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int initialize_traversal_mapper(int *slot, uint32_t owner_pid) {
    *slot = -1;
    for (int i = 0; i < MAX_TASKS; i++) {
        if (dir_map[i] == NULL) {
            *slot = i;
            break;
        }
    }

    if (*slot < 0) {
        DEBUG_FS_TASK("[FS_TASK][DIR_MAPPER]: No free traversal slots\n");
        return STATUS_ERROR;
    }

    dir_traversal_t *entry = (dir_traversal_t *)kmalloc(sizeof(dir_traversal_t));

    if (entry == NULL) {
        DEBUG_FS_TASK("[FS_TASK][DIR_MAPPER]: Heap allocation failed\n");
        return STATUS_ERROR;
    }

    memset(entry, 0, sizeof(dir_traversal_t));
    entry->owner_pid = owner_pid;
    dir_map[*slot]   = entry;
    return STATUS_OK;
}

/**
 * dir_traversal_mapper - Stores or appends a directory chain for a task.
 * @param owner_pid: PID of the task owning the traversal map.
 * @param dirent_array: array of directory entries to store.
 * @param dirent_array_len: number of entries in dirent_array.
 *
 * Description:
 * Looks up an existing dir_map entry for owner_pid or initializes a new one, then
 * appends up to the capacity of entry->dirents and updates dirents_length.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int dir_traversal_mapper(uint32_t owner_pid, raw_dirents_t *dirent_array,
                                uint32_t dirent_array_len) {
    int slot = -1;

    for (int i = 0; i < MAX_TASKS; i++) {
        if (dir_map[i] != NULL && dir_map[i]->owner_pid == owner_pid) {
            DEBUG_FS_TASK("[FS_TASK][DIR_MAPPER]: entry found with slot: %d\n", i);
            slot = i;
            break;
        }
    }

    if (slot == -1 && initialize_traversal_mapper(&slot, owner_pid) == STATUS_ERROR) {
        DEBUG_FS_TASK("[FS_TASK][DIR_MAPPER]: Initializing map wen wrong\n");
        return STATUS_ERROR;
    }

    dir_traversal_t *entry = dir_map[slot];
    if (grow_raw_dirents_table(entry, entry->dirents_length + dirent_array_len) == STATUS_ERROR) {
        DEBUG_FS_TASK("[FS_TASK][Description]: Growing dirent chain table went wrong.\n");
        return STATUS_ERROR;
    }

    uint32_t base_count   = entry->dirents_length;
    uint32_t slots_filled = entry->dirents_cap - base_count;
    uint32_t copy_count   = dirent_array_len < slots_filled ? dirent_array_len : slots_filled;

    DEBUG_FS_TASK("[FS_TASK][MAPPER]: Copying %d entries to dirents\n", copy_count);

    if (copy_count > 0 && dirent_array != NULL) {
        memcpy(&entry->dirents[base_count], dirent_array, copy_count * sizeof(raw_dirents_t));
    }

    entry->dirents_length = base_count + copy_count;
    DEBUG_FS_TASK("[FS_TASK][MAPPER]: owner_pid: %d, dirents_length: %d\n", owner_pid, entry->dirents_length);
    DEBUG_FS_TASK("[FS_TASK][MAPPER]: Dirents cap: %d\n", entry->dirents_cap);

    return STATUS_OK;
}

/**
 * dir_get_direction - Fetches the directory traversal entry for a task.
 * @param owner_pid: PID of the task to look up.
 *
 * Description:
 * Scans dir_map for an active entry matching owner_pid so callers can resolve the
 * task's current working directory cluster.
 *
 * Return: pointer to dir_traversal_t || NULL
 */
static dir_traversal_t *dir_get_direction(uint32_t owner_pid) {
    for (int i = 0; i < MAX_TASKS; i++) {
        if (dir_map[i] != NULL && dir_map[i]->owner_pid == owner_pid) {
            DEBUG_FS_TASK("[FS_TASK][GET_DIRECTION]: directions found. Directions length %d!\n", dir_map[i]->dirents_length);

            /*for (uint32_t j = 0; j < dir_map[i]->dirents_cap; j++) {
                DEBUG_FS_TASK("[FS_TASK][GET_DIRECTION]: index %d\n", j);
                DEBUG_FS_TASK("base_cluster %d\n", dir_map[i]->dirents[j].base_cluster);
                DEBUG_FS_TASK("parent_cluster  %d\n", dir_map[i]->dirents[j].parent_cluster);
            }*/
            return dir_map[i];
        }
    }
    DEBUG_FS_TASK("[FS_TASK][GET_DIRECTION]: directions not found for task pid: %d!\n", owner_pid);
    return NULL;
}

/**
 * fs_alloc_fd - Creates an fd table entry for an opened file.
 * @param owner_pid: PID of the task opening the file.
 * @param base_cluster: starting cluster of the file.
 * @param parent_cluster: cluster of the parent directory.
 * @param size: file size in bytes.
 * @param flags: open flags (such as O_APPEND or O_RDONLY).
 * @param file_attr: FAT32 attribute byte of the entry.
 *
 * Description:
 * Allocates a free slot in fd_entry_table, populates file metadata and initial offset,
 * and returns the allocated descriptor index.
 *
 * Return: index of the entry || STATUS_ERROR
 */
static int fs_alloc_fd(uint32_t owner_pid, uint32_t base_cluster, uint32_t parent_cluster, uint32_t size,
                       uint32_t flags, uint8_t file_attr) {
    int slot = -1;

    for (int i = 2; i < MAX_FD_ENTRIES; i++) {
        if (fd_entry_table[i] == NULL) {
            slot = i;
            break;
        }
    }

    if (slot == -1) {
        ERROR("[FS_TASK][ALLOC_FD]: No free slots on the fd_table. Aborting\n");
        return STATUS_ERROR;
    }

    fd_entry_t *entry = (fd_entry_t *)kmalloc(sizeof(fd_entry_t));
    if (entry == NULL) {
        ERROR("[FS_TASK][ALLOC_FD]: could not allocate entry. Aborting\n");
        return STATUS_ERROR;
    }

    entry->owner_pid        = owner_pid;
    entry->cwd.base_cluster = base_cluster;
    entry->cwd.parent_cluster  = parent_cluster;
    entry->cwd.size         = size;
    entry->fd               = slot;
    entry->curr_offset      = 0;

    if (flags & O_APPEND) {
        entry->curr_offset = size;
    }

    entry->flags          = flags;
    entry->cwd.attributes = file_attr;

    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: fd table created\n");
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: base_cluster: %d\n", base_cluster);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: parent_cluster: %d\n", parent_cluster);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: size: %d\n", size);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: fd: %d\n", slot);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: current_offset: %d\n", entry->curr_offset);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: flags: %d\n", flags);
    DEBUG_FS_TASK("[FS_TASK][ALLOC_FD]: attr: %d\n", file_attr);

    fd_entry_table[slot] = entry;
    return slot;
}

/**
 * read - Reads an opened file into the request buffer.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Looks up the fd entry from req->struct_key, allocates a temporary buffer, reads the
 * FAT32 file contents, caps the copy to req->buffer_size, and updates req->buffer_size.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int read(request_table *req) {
    const fd_entry_t *entry = fd_entry_table[req->struct_key];
    if (entry == NULL) {
        ERROR("[FS_TASK][READ]: entry not found\n");
        return STATUS_ERROR;
    }

    uint8_t *buf = (uint8_t *)kmalloc(entry->cwd.size + 1);
    if (buf == NULL) {
        ERROR("[FS_TASK][READ]: buffer unallocated\n");
        return STATUS_ERROR;
    }

    if (fat32_read_file(entry->cwd.base_cluster, entry->cwd.size, buf) == STATUS_ERROR) {
        ERROR("[FS_TASK][READ]: Reading the file did not succeed\n");
        kfree(buf);
        return STATUS_ERROR;
    }

    int cap = req->buffer_size < entry->cwd.size ? req->buffer_size : entry->cwd.size;

    DEBUG_FS_TASK("[FS_TASK][READ]: Capping buffer at index: %d\n", cap);
    buf[cap] = '\0';
    DEBUG_FS_TASK("[FS_TASK][READ]: memcpy to req.buf with size: %d\n", cap);
    memcpy(req->buf, (char *)buf, cap);
    req->buffer_size = cap;
    kfree(buf);
    return STATUS_OK;
}

/**
 * open - Opens or creates a file relative to the task's traversal map or root.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Resolves the starting cluster from dir_map if available, creates a new archive entry
 * when O_CREAT is set, or locates the file, rejects directories, and allocates an fd.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int open(request_table *req) {
    uint32_t base_cluster     = 0;
    uint32_t parent_cluster      = 0;
    uint32_t file_size        = 0;
    uint8_t file_attr         = 0;
    uint32_t starting_cluster = f32_fs.root_cluster;
    const char *path          = req->buf;
    char dirent_name[TASK_NAME_LENGTH];

    const dir_traversal_t *map = dir_get_direction(req->caller_pid);

    if (map != NULL && map->dirents_length > 0) {
        starting_cluster = map->dirents[map->dirents_length - 1].base_cluster;
    }

    if (req->flags == O_CREAT) {
        if (fat32_create_dirent(starting_cluster, req->buf, FAT32_ATTR_ARCHIVE) == STATUS_ERROR) {
            ERROR("[FS_TASK][OPEN]: Could not create file.\n");
            return STATUS_ERROR;
        }
        req->struct_key = 0;
        return STATUS_OK;
    }

    if (fat32_find_cluster(starting_cluster, path, &base_cluster,
                           &parent_cluster, &file_size, dirent_name, &file_attr) == STATUS_ERROR) {
        ERROR("[FS_TASK][OPEN]: Could not find file.\n");
        return STATUS_ERROR;
    }

    if (file_attr == FAT32_ATTR_DIRECTORY) {
        ERROR("[FS_TASK][OPEN]: Cannot open a directory.\n");
        return STATUS_ERROR;
    }

    int fd = fs_alloc_fd(req->caller_pid, base_cluster, parent_cluster, file_size, req->flags, file_attr);
    if (fd == STATUS_ERROR) {
        ERROR("[FS_TASK][OPEN]: Invalid fd number. Terminating request\n");
        return STATUS_ERROR;
    }

    req->struct_key = fd;
    return STATUS_OK;
}

/**
 * create - Creates a directory entry or chain under the task's base directory.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Uses the caller's last mapped directory cluster (or root) and calls fat32_mkdirp when
 * req->buffer_size exceeds 8, otherwise fat32_create_dirent for a single directory.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int create(request_table *req) {
    DEBUG_FS_TASK("[FS_TASK][CREATE]: Creating a new directory for %s\n", req->buf);
    uint32_t base_directory    = f32_fs.root_cluster;
    const dir_traversal_t *map = dir_get_direction(req->caller_pid);

    if (map != NULL && map->dirents_length > 0) {
        base_directory = map->dirents[map->dirents_length - 1].base_cluster;
        DEBUG_FS_TASK("[FS_TASK][CREATE]: Using base_directory_cluster: %d\n", base_directory);
    }

    if (req->buffer_size > 8) {
        if (fat32_mkdirp(base_directory, req->buf) == STATUS_ERROR) {
            ERROR("[FS_TASK][CREATE]: mkdirp failed!\n");
            return STATUS_ERROR;
        }
    } else {
        if (fat32_create_dirent(base_directory, req->buf, FAT32_ATTR_DIRECTORY) == STATUS_ERROR) {
            ERROR("[FS_TASK][CREATE]: mkdir failed!\n");
            return STATUS_ERROR;
        }
    }

    return STATUS_OK;
}

/**
 * write - Writes req->buf to an opened file and updates directory metadata.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Validates the fd entry and write permissions, writes data at curr_offset, updates
 * curr_offset and size (appending or overwriting), and syncs the directory entry size.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int write(request_table *req) {
    fd_entry_t *entry = fd_entry_table[req->struct_key];
    if (entry == NULL) {
        ERROR("[FS_TASK][WRITE]: entry not found\n");
        return STATUS_ERROR;
    }

    if (entry->flags & O_RDONLY) {
        ERROR("[FS_TASK][WRITE]: File opened in read mode\n");
        return STATUS_ERROR;
    }

    if (fat32_write_file_at_offset(entry->cwd.base_cluster, entry->curr_offset,
                                   (const uint8_t *)req->buf, req->buffer_size) == STATUS_ERROR) {
        ERROR("[FS_TASK][WRITE]: Could not write to opened file\n");
        return STATUS_ERROR;
    }

    DEBUG_FS_TASK("[FS_TASK][WRITE]: Write was successful\n");
    if (entry->flags & O_APPEND) {
        entry->curr_offset += req->buffer_size;
        entry->cwd.size += req->buffer_size;
    } else {
        entry->curr_offset = req->buffer_size;
        entry->cwd.size    = req->buffer_size;
    }

    if (fat32_update_dirent_size(entry->cwd.parent_cluster, entry->cwd.base_cluster,
                                 entry->cwd.size) == STATUS_ERROR) {
        ERROR("[FS_TASK][WRITE]: Could not update file\n");
        return STATUS_ERROR;
    }

    DEBUG_FS_TASK("[FS_TASK][WRITE]: current offset %d and size %d\n",
                  entry->curr_offset, entry->cwd.size);
    return STATUS_OK;
}

/**
 * close - Closes and frees an opened file descriptor entry.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Removes the fd_entry_table slot referenced by req->struct_key and frees its memory.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int close(request_table *req) {
    fd_entry_t *entry = fd_entry_table[req->struct_key];
    if (entry == NULL) {
        ERROR("[FS_TASK][CLOSE]: entry not found\n");
        return STATUS_ERROR;
    }

    DEBUG_FS_TASK("[FS_TASK][CLOSE]: Closing fd: %d\n", entry->fd);
    fd_entry_table[req->struct_key] = NULL;
    kfree(entry);
    return STATUS_OK;
}

/**
 * handle_backwards_movement * Pops one directory level from a task's traversal map.
 * @param map: pointer to the task's dir_traversal_t entry (may be NULL).
 * @param req: pointer to a request_table entry receiving the new directory name.
 *
 * Description:
 * Steps back toward root for ".." / "../" requests by decrementing dirents_length,
 * resetting to root when empty, and copying the parent directory name into req->buf.
 *
 * Return: STATUS_OK
 */
static int handle_backwards_movement(dir_traversal_t *map, request_table *req) {
    const char *root_name = " ";
    uint32_t copy_len     = req->buffer_size < 1 ? req->buffer_size : 1;
    if (map == NULL || map->dirents_length == 0) {
        memcpy(req->buf, root_name, copy_len);
        req->buf[copy_len] = '\0';
        req->buffer_size   = copy_len;
        return STATUS_OK;
    }

    map->dirents_length--;

    if (map->dirents_length == 0) {
        memset(map->dirents, 0, map->dirents_cap * sizeof(*map->dirents));
        memcpy(req->buf, root_name, copy_len);
        req->buf[copy_len] = '\0';
        req->buffer_size   = copy_len;
        DEBUG_FS_TASK("[FS_TASK][FIND]: Moved back to root cluster %d\n", f32_fs.root_cluster);
        return STATUS_OK;
    }

    uint32_t prev_dir     = map->dirents_length - 1;
    uint32_t dir_name_len = strlen((char *)map->dirents[prev_dir].name);
    copy_len              = req->buffer_size < dir_name_len ? req->buffer_size : dir_name_len;
    memcpy(req->buf, map->dirents[prev_dir].name, copy_len);
    req->buf[copy_len] = '\0';
    req->buffer_size   = copy_len;

    DEBUG_FS_TASK("[FS_TASK][FIND]: Moved back to %s, cluster: %d\n",
                  map->dirents[prev_dir].name, map->dirents[prev_dir].base_cluster);
    return STATUS_OK;
}

/**
 * find - Resolves directory navigation and updates the traversal map.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Delegates ".." and "../" to handle_backwards_movement; otherwise searches FAT32 from
 * the current mapped cluster (or root), writes the final segment name to req->buf, and
 * records the chain in dir_map.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int find(request_table *req) {
    uint32_t starting_cluster = f32_fs.root_cluster;
    const char *path          = req->buf;

    dir_traversal_t *map      = dir_get_direction(req->caller_pid);

    if (strcmp(path, "../") == 0 || strcmp(path, "..") == 0) {
        return handle_backwards_movement(map, req);
    }

    if (map != NULL && map->dirents_length > 0) {
        starting_cluster = map->dirents[map->dirents_length - 1].base_cluster;
        DEBUG_FS_TASK("[FS_TASK][FIND]: directions found. starting cluster %d\n", starting_cluster);
    }

    uint32_t dirents_len = 0, dirents_cap = FS_INITIAL_DIRENT_CAP * sizeof(raw_dirents_t);
    raw_dirents_t *dirents = kmalloc(dirents_cap);

    if (dirents == NULL) {
        ERROR("[FS_TASK][FIND]: Was unable to reserve dirents array from heap.\n");
        return STATUS_ERROR;
    }

    while (1) {
        int status = fat32_find_dirent(starting_cluster, path, dirents, &dirents_len, dirents_cap);

        if (status == STATUS_ERROR) {
            ERROR("[FS_TASK][FIND]: Could not find dirent\n");
            kfree(dirents);
            return STATUS_ERROR;
        } else if (status == STATUS_OK) {
            if (dirents_len == 0) {
                ERROR("[FS_TASK][FIND]: Empty dirents chain\n");
                kfree(dirents);
                return STATUS_ERROR;
            }
            break;
        }

        DEBUG_FS_TASK("[FS_TASK][FIND]: Increasing dirents size\n");
        dirents_cap          = dirents_cap * 2;
        raw_dirents_t *temp = krealloc(dirents, dirents_cap * sizeof(*temp));
        if (temp == NULL) {
            ERROR("[FS_TASK][FIND]: Was unable to realloc dirents\n");
            kfree(dirents);
            return STATUS_ERROR;
        }

        dirents = temp;
    }

    // Target is always the last one in the array. Trust me bro.
    uint32_t target          = dirents_len - 1;
    uint32_t dirent_name_len = strlen((char *)dirents[target].name);
    uint32_t copy_length     = req->buffer_size < dirent_name_len ? req->buffer_size : dirent_name_len;
    memcpy(req->buf, dirents[target].name, copy_length);
    req->buf[copy_length] = '\0';
    req->buffer_size      = copy_length;

    if (dir_traversal_mapper(req->caller_pid, dirents, dirents_len) == STATUS_ERROR) {
        DEBUG_FS_TASK("[FS_TASK][FIND]: Making a traversal, map failed\n");
        kfree(dirents);
        return STATUS_ERROR;
    }

    kfree(dirents);

    return STATUS_OK;
}

/**
 * fs_return_vdir_tasks - Returns formated list of tasks.
 * @param req: pointer to an request_table entry
 *
 * Description:
 * This function makes a directory looking lists of tasks currently created.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int fs_return_vdir_tasks(request_table *req) {
    DEBUG_FS_TASK("[FS_TASK][R_VIRT_DIR_TASKS]: Returning vdir tasks\n");
    int read_size     = 0;

    char *list_buffer = (char *)kmalloc(req->buffer_size + 1);

    if (list_buffer == NULL) {
        ERROR("[FS_TASK][R_VIRT_DIR_TASKS]: Was unable to allocate buffer. Aborting\n");
        return STATUS_ERROR;
    }

    for (int i = 0; i < MAX_TASKS; i++) {
        if (virt_tasks_dir[i].slot_used == 1) {
            char spid[10];
            itoa(virt_tasks_dir[i].pid, spid);

            DEBUG_FS_TASK("[FS_TASK][R_VIRT_DIR_TASKS]: spid: %s\n", spid);

            int spid_len       = strlen(spid);
            int name_len       = strlen(virt_tasks_dir[i].name);
            int required_space = spid_len + 1 + name_len + 1;

            if (read_size + required_space > (int)req->buffer_size) {
                break;
            }

            memcpy(&list_buffer[read_size], spid, spid_len);
            read_size += spid_len;

            list_buffer[read_size] = '/';
            read_size += 1;

            memcpy(&list_buffer[read_size], virt_tasks_dir[i].name, name_len);
            read_size += name_len;

            list_buffer[read_size] = '\n';
            read_size += 1;
        }
    }

    list_buffer[read_size] = '\0';

    memcpy(req->buf, list_buffer, read_size);
    req->buffer_size    = read_size;
    req->buf[read_size] = '\0';
    DEBUG_FS_TASK("[FS_TASK][R_VIRT_DIR_TASKS]: Returning %s\n", req->buf);
    kfree(list_buffer);
    return STATUS_OK;
}

/**
 * list - Lists directory contents.
 * @param req: pointer to an request_table entry
 *
 * Description:
 * This function lists the contents of the current directory. It checks if there is a
 * directory_traversal entry for the requester to determine the starting cluster. Otherwise,
 * it uses the root cluster. The directory contents are read into a local buffer, then
 * copied to the request_table req->buf buffer, and the read size is updated.
 *
 * Context: Used by the ls command to view contents of the current working directory.
 * Return: STATUS_OK || STATUS_ERROR
 */
static int list(request_table *req) {

    if (req->request_type == LIST && strncmp(req->buf, "SYS_INFO/TASKS", strlen("SYS_INFO/TASKS")) == 0) {
        return fs_return_vdir_tasks(req);
    }

    uint32_t base_cluster = f32_fs.root_cluster;
    uint32_t dirents_len = 0, dirents_cap = FS_INITIAL_DIRENT_CAP;
    const dir_traversal_t *map = dir_get_direction(req->caller_pid);

    if (map != NULL && map->dirents_length > 0) {
        base_cluster = map->dirents[map->dirents_length - 1].base_cluster;
        DEBUG_FS_TASK("[FS_TASK][LIST]: directions found. starting cluster %d\n", base_cluster);
    }

    raw_dirents_t *dirents = (raw_dirents_t *)kmalloc(dirents_cap * sizeof(raw_dirents_t));

    if (dirents == NULL) {
        ERROR("[FS_TASK][LIST]: Could not allocate a buffer at this time.\n");
        return STATUS_ERROR;
    }
    memset(dirents, 0, dirents_cap * sizeof(raw_dirents_t));

    while (1) {
        int status = fat32_list_dir(base_cluster, dirents, &dirents_len, dirents_cap);

        if (status == STATUS_ERROR) {
            ERROR("[FS_TASK][LIST]: Could not find dirent\n");
            kfree(dirents);
            return STATUS_ERROR;
        } else if (status == STATUS_OK) {
            if (dirents_len == 0) {
                ERROR("[FS_TASK][LIST]: Empty dirents chain\n");
                kfree(dirents);
                return STATUS_ERROR;
            }
            break;
        }

        DEBUG_FS_TASK("[FS_TASK][LIST]: Increasing dirents size\n");
        dirents_cap          = dirents_cap * 2;
        raw_dirents_t *temp = krealloc(dirents, dirents_cap * sizeof(*temp));
        if (temp == NULL) {
            ERROR("[FS_TASK][LIST]: Was unable to realloc dirents\n");
            kfree(dirents);
            return STATUS_ERROR;
        }

        dirents = temp;
    }

    dirents_t *uspace_chain_variant = (dirents_t *)req->buf;
    uint32_t max_fit                = req->buffer_size / sizeof(dirents_t);
    uint32_t copy_count             = max_fit > dirents_len ? dirents_len : max_fit;

    for (uint32_t i = 0; i < copy_count; i++) {
        dirents_t *uentry      = &uspace_chain_variant[i];
        raw_dirents_t *kentry = &dirents[i];

        uentry->date           = kentry->date;
        uentry->time           = kentry->time;
        uentry->attributes     = kentry->attributes;
        uentry->size           = kentry->size;

        int name_len           = strlen((char *)kentry->name);
        memcpy(uentry->name, kentry->name, name_len);
        uentry->name[name_len] = '\0';
    }

    req->buffer_size = copy_count * sizeof(dirents_t);

    kfree(dirents);
    return STATUS_OK;
}

/**
 * free - Frees resources allocated for a task.
 * @param req: pointer to an request_table entry
 *
 * Description:
 * This function cleans up file system structures when a task exits. It iterates through the
 * fd_entry_table and dir_map arrays, freeing every entry that matches the caller_pid of the request
 * and clearing the slots back to NULL.
 *
 * Context: Called during task cleanup to prevent memory leaks.
 * Return: STATUS_OK || STATUS_ERROR
 */
static int free(request_table *req) {
    DEBUG_FS_TASK("[FS_TASK][FREE]: Freeing allocated tables for %d\n", req->target_pid);

    for (int i = 0; i < MAX_FD_ENTRIES; i++) {
        if (fd_entry_table[i] != NULL && fd_entry_table[i]->owner_pid == req->target_pid) {
            DEBUG_FS_TASK("[FS_TASK][FREE]: FD entry found, freeing\n");
            kfree(fd_entry_table[i]);
            fd_entry_table[i] = NULL;
        }
    }

    for (int i = 0; i < MAX_TASKS; i++) {
        if (dir_map[i] != NULL && dir_map[i]->owner_pid == req->target_pid) {
            DEBUG_FS_TASK("[FS_TASK][FREE]: directory map entry found, freeing\n");
            kfree(dir_map[i]->dirents);
            kfree(dir_map[i]);
            dir_map[i] = NULL;
            break;
        }
    }

    DEBUG_FS_TASK("[FS_TASK][FREE]: Freeing succesfull\n");
    return STATUS_OK;
}

/**
 * delete - Deletes a directory entry by path or the caller's current mapped entry.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Uses the caller's mapped directory cluster as starting_cluster, resolves req->buf via
 * fat32_find_dirent (or falls back to the mapped entry when path is empty), and removes it.
 *
 * Return: STATUS_OK || STATUS_ERROR
 */
static int delete(request_table *req) {
    DEBUG_FS_TASK("[FS_TASK][DELETE]: Deleting directory entry: %s\n", req->buf);
    uint32_t starting_cluster  = f32_fs.root_cluster;
    uint32_t out_base_cluster  = 0;
    uint32_t out_parent_cluster   = 0;
    const char *path           = req->buf;

    const dir_traversal_t *map = dir_get_direction(req->caller_pid);

    if (map != NULL && map->dirents_length > 0) {
        starting_cluster = map->dirents[map->dirents_length - 1].base_cluster;
        DEBUG_FS_TASK("[FS_TASK][DELETE]: directions found. starting cluster %d\n", starting_cluster);
    }

    if (path == NULL || path[0] == '\0') {
        if (map == NULL || map->dirents_length == 0) {
            ERROR("[FS_TASK][DELETE]: No target entry to delete\n");
            return STATUS_ERROR;
        }
        out_base_cluster = map->dirents[map->dirents_length - 1].base_cluster;
        out_parent_cluster  = map->dirents[map->dirents_length - 1].parent_cluster;

        if (fat32_delete_dirent(out_base_cluster, out_parent_cluster) == STATUS_ERROR) {
            ERROR("[FS_TASK][DELETE]: Failed to delete entry.\n");
            return STATUS_ERROR;
        }

        DEBUG_FS_TASK("[FS_TASK][DELETE]: Target deleted\n");
        return STATUS_OK;
    }

    raw_dirents_t dirents[FS_INITIAL_DIRENT_CAP];
    uint32_t dirents_len = 0;

    if (fat32_find_dirent(starting_cluster, path,
                          dirents, &dirents_len, FS_INITIAL_DIRENT_CAP) == STATUS_ERROR ||
        dirents_len == 0) {
        ERROR("[FS_TASK][DELETE]: Could not find dirent\n");
        return STATUS_ERROR;
    }

    out_base_cluster = dirents[dirents_len - 1].base_cluster;
    out_parent_cluster  = dirents[dirents_len - 1].parent_cluster;
    DEBUG_FS_TASK("[FS_TASK][DELETE]: target base_cluster %d, parent_cluster %d\n",
                  out_base_cluster, out_parent_cluster);

    if (fat32_delete_dirent(out_base_cluster, out_parent_cluster) == STATUS_ERROR) {
        ERROR("[FS_TASK][DELETE]: Failed to delete entry.\n");
        return STATUS_ERROR;
    }

    // DEBUG_FS_TASK("[FS_TASK][DELETE]: Target deleted\n");
    return STATUS_OK;
}

/**
 * fs_handle_request - Dispatches an incoming filesystem request.
 * @param req: pointer to a request_table entry.
 *
 * Description:
 * Validates the request opcode and handler, executes the operation, updates status and
 * priority, and wakes the caller if wfr is set.
 *
 * Return: void
 */
static void fs_handle_request(request_table *req) {
    task_t *fs_task = task_get(fs_clerk_pid);

    if (fs_task == NULL || req == NULL) {
        return;
    }

    if (req->request_type >= FS_OPCODE_COUNT || fs_fn_table[req->request_type] == NULL) {
        return;
    }

    req->status       = fs_fn_table[req->request_type](req) == STATUS_OK ? COMPLETE : FAILED;

    fs_task->priority = PRIORITY_NORMAL;

    if (req->wfr == false) {
        req->status = TERMINATED;
        return;
    }

    scheduler_wake_task(req->caller_pid);
}

/**
 * fs_maintain_virt_dir - Updates the virtual task directory listing.
 *
 * Description:
 * This function clears the virt_tasks_dir array and rebuilds it by polling the active task list.
 * It skips kernel tasks and dead tasks, copying the PID and name of active user tasks into the
 * virtual directory table so they can be exposed to userspace.
 *
 * Context: Called to keep the virtual task path up to date with the system state.
 */
void fs_maintain_virt_dir() {

    // DEBUG_FS_TASK("[FS_TASK][M_VIRT_DIR]: Maintaining virtual directory\n");
    memset(virt_tasks_dir, 0, sizeof(virt_tasks_dir));

    for (int i = 0; i < MAX_TASKS; i++) {
        const task_t *temp_task = task_get(i);

        if (temp_task == NULL || temp_task->task_mode == KERNEL_TASK || temp_task->state == TASK_DEAD) {
            continue;
        }

        virt_tasks_dir[i].pid = temp_task->pid;

        memcpy(virt_tasks_dir[i].name, temp_task->name, sizeof(virt_tasks_dir[i].name) - 1);
        virt_tasks_dir[i].name[sizeof(virt_tasks_dir[i].name) - 1] = '\0';

        virt_tasks_dir[i].slot_used                                = 1;
        // DEBUG_FS_TASK("[FS_TASK][M_VIRT_DIR]: Added %d - %s to virtual directory\n", virt_tasks_dir[i].pid, virt_tasks_dir[i].name);
    }
}

/**
 * fs_task_loop - Entry point function used when clerk is created at boot.
 *
 * Description:
 * When a request is made by userspace task fs_task is woken and starts handling
 * requests from this function afeter all the requests have been handled it goes
 * to thru the blankie protocol
 *
 */
void fs_task_loop() {
    fs_maintain_virt_dir();
    while (1) {
        request_table *req = ledger_fetch_next_req(fs_clerk_pid);

        if (req != NULL) {
            if (req->status == PENDING || req->status == IN_PROGRESS) {
                fs_handle_request(req);
            }
        }

        fs_maintain_virt_dir();

        blankie_activate(fs_clerk_pid);
    }
}

/**
 * fs_recovery - tries to remove malicious request.
 *
 * Description:
 * In a case where fs_task has made a critical error we come here via isr
 * handler to try remove malicious request then reset stack via blankie
 *
 * Context: to remove request and wake the caller.
 */
static void fs_recovery() {
    ERROR("[FS_TASK][RECOVERY]: PROTOCOL HAIL MARY LAUNCHED\n");
    ledger_check_request(fs_clerk_pid);
    blankie_activate(fs_clerk_pid);
}

void fs_init(const task_t *fs_clerk) {
    register_hail_mary_function(fs_clerk_pid, fs_recovery);
#if defined(__x86_64__)
    blankie_register(fs_clerk_pid, fs_clerk->context.rip, fs_clerk->kernel_stack);
#else
    blankie_register(fs_clerk_pid, fs_clerk->context.eip, fs_clerk->kernel_stack);
#endif
    memset(fs_fn_table, 0, sizeof(fs_fn_table));
    fs_fn_table[FREE]   = free;
    fs_fn_table[OPEN]   = open;
    fs_fn_table[READ]   = read;
    fs_fn_table[WRITE]  = write;
    fs_fn_table[CREATE] = create;
    fs_fn_table[FIND]   = find;
    fs_fn_table[LIST]   = list;
    fs_fn_table[DELETE] = delete;
    fs_fn_table[CLOSE]  = close;
}
