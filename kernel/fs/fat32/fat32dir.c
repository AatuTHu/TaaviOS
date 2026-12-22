#include "config.h"
#include "fat32.h"
#include "klog.h"
#include "kmalloc.h"
#include "kstring.h"
#include <stdbool.h>
#include <stdint.h>

static void append_str(uint8_t *out_buf, uint32_t *out_size, const char *str) {
    while (*str) {
        out_buf[(*out_size)++] = (uint8_t)*str++;
    }
    out_buf[*out_size] = '\0';
}

static uint32_t dirent_cluster(const fat32_dirent_t *entry) {
    return (entry->cluster_high << 16) | entry->cluster_low;
}

static bool is_free_slot(const fat32_dirent_t *entry) {
    return entry->name[0] == FAT32_DIRENT_FREE ||
           entry->name[0] == FAT32_DIRENT_DELETED;
}

/**
 * fat32_list_dir() - lists all directories
 *
 * @dir_cluster: starting directory cluster.
 * Description:
 * This function creates a string form dirents of all the entries on the given cluster.
 * Formatting the string as ID:identifier:/N:name/S:size/T:timestamp\n\0
 *
 * return void;
 */
void fat32_list_dir(uint32_t dir_cluster, uint8_t *out_buf, uint32_t *out_size) {
    uint8_t *buf = __fat32_allocate_buffer();
    if (buf == INVALID_BUFFER)
        return;

    if (__fat32_read_cluster(dir_cluster, buf) == STATUS_ERROR) {
        ERROR("[FAT32][LIST_DIR]: Could not read cluster. Aborting\n");
        kfree(buf);
        return;
    }

    const fat32_dirent_t *entries = (const fat32_dirent_t *)buf;
    uint32_t max_entries          = __fat32_calculate_max_dir_entries();

    *out_size                     = 0;
    out_buf[0]                    = '\0';

    for (uint32_t i = 0; i < max_entries; i++) {
        const fat32_dirent_t *entry = &entries[i];

        if (entry->name[0] == FAT32_DIRENT_FREE)
            break;
        if (entry->name[0] == FAT32_DIRENT_DELETED)
            continue;
        if ((entry->attributes & FAT32_LONG_FILE_NAME) == FAT32_LONG_FILE_NAME)
            continue;
        if (memcmp(entry->name, ".          ", 11) == 0 ||
            memcmp(entry->name, "..         ", 11) == 0)
            continue;

        bool is_dir = entry->attributes & FAT32_ATTR_DIRECTORY;
        append_str(out_buf, out_size, is_dir ? "ID:D/N:" : "ID:F/N:");

        char name_buf[12];
        memcpy(name_buf, entry->name, 11);
        name_buf[11] = '\0';
        append_str(out_buf, out_size, name_buf);
        append_str(out_buf, out_size, "/S:");

        char size_buf[11];
        itoa(entry->size, size_buf);
        append_str(out_buf, out_size, size_buf);
        append_str(out_buf, out_size, "/\n");

        DEBUG_FAT32("[FAT32][LIST_DIR]: name: %s\n", name_buf);
        DEBUG_FAT32("[FAT32][LIST_DIR]: out_size: %d\n", *out_size);
    }

    kfree(buf);
    return;
} // list_dir

/**
 * fat32_mkdirp() - Creates directory entry.
 *
 * @param parent_cluster: starting directory cluster
 * @param path: directory path
 *
 * Description:
 * This function makes a chain of directories as long as the path is.
 * Before making a new directory it checks if one with the same name exists,
 * thus preventing duplication.
 *
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_mkdirp(uint32_t parent_cluster, const char *path) {
    DEBUG_FAT32("[FAT32][MKDIRP]: Current parent_cluster %d\n", parent_cluster);
    DEBUG_FAT32("[FAT32][MKDIRP]: Current path %s\n", path);

    uint8_t *buf = __fat32_allocate_buffer();
    if (buf == INVALID_BUFFER)
        return STATUS_ERROR;

    uint32_t current_cluster = parent_cluster;
    uint32_t max_entries     = __fat32_calculate_max_dir_entries();
    uint8_t name83[11];

    while (*path) {
        if (__fat32_read_cluster(current_cluster, buf) == STATUS_ERROR) {
            ERROR("[FAT32][MKDIRP]: Could not read cluster\n");
            goto error_case;
        }

        fat32_dirent_t *entries = (fat32_dirent_t *)buf;

        if (__fat32_walk_dir_path(&path, name83) == STATUS_ERROR) {
            DEBUG_FAT32("[FAT32][MKDIRP]: Problem in path walking");
            goto error_case;
        }

        bool found = false;
        for (uint32_t i = 0; i < max_entries; i++) {
            if (is_free_slot(&entries[i]))
                continue;

            if (memcmp(name83, entries[i].name, 11) == 0 &&
                (entries[i].attributes & FAT32_ATTR_DIRECTORY)) {
                current_cluster = dirent_cluster(&entries[i]);
                found           = true;
                break;
            }
        }

        if (found) {
            DEBUG_FAT32("[FAT32][MKDIRP]: match found!\n");
            continue;
        }

        bool slot_found = false;
        for (uint32_t i = 0; i < max_entries; i++) {
            if (!is_free_slot(&entries[i]))
                continue;

            uint32_t new_cluster = __fat32_alloc_cluster();
            if (new_cluster == INVALID_CLUSTER) {
                ERROR("[FAT32][MKDIRP]: failed to allocate new cluster\n");
                goto error_case;
            }

            if (__fat32_set_cluster(new_cluster, FAT32_CLUSTER_EOC) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIRP]: failed to set cluster as EOC\n");
                goto error_case;
            }

            memcpy(entries[i].name, name83, 11);
            memset(entries[i].reserved, 0, sizeof(entries[i].reserved));
            entries[i].cluster_low  = new_cluster & 0xFFFF;
            entries[i].cluster_high = (new_cluster >> 16) & 0xFFFF;
            entries[i].attributes   = FAT32_ATTR_DIRECTORY;
            entries[i].size         = 0;
            entries[i].time         = 0;
            entries[i].date         = 0;

            if (__fat32_write_cluster(current_cluster, buf) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIRP]: Failed to write directory entry to disk\n");
                goto error_case;
            }

            // Wipe buffer empty and then format cluster to be empty
            memset(buf, 0, f32_fs.sectors_per_cluster * FAT32_SECTOR_SIZE);
            if (__fat32_write_cluster(new_cluster, buf) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIRP]: Failed to format cluster on the disk\n");
                goto error_case;
            }

            current_cluster = new_cluster;
            slot_found      = true;
            break;
        }

        if (!slot_found) {
            current_cluster = __fat32_link_cluster_chain(current_cluster);
            if (current_cluster == INVALID_CLUSTER)
                goto error_case;
        }
    }

    DEBUG_FAT32("[FAT32][MKDIRP]: end of path\n");
    kfree(buf);
    return STATUS_OK;

error_case:
    kfree(buf);
    return STATUS_ERROR;
} // create_mkdirp

/**
 * fat32_update_dirent_size() - Updates directory metadata.
 *
 * @dir_cluster:  directory cluster
 * @file_cluster: child of directory cluster
 * @new_size:     new size in bytes
 *
 * Description:
 * After a successful write we want to update a specific file in a specific directory.
 * This function searches the right one and updates the metadata to disk.
 *
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_update_dirent_size(uint32_t dir_cluster, uint32_t file_cluster, uint32_t new_size) {
    uint8_t *buf = __fat32_allocate_buffer();
    if (buf == INVALID_BUFFER)
        return STATUS_ERROR;

    if (dir_cluster == 0)
        dir_cluster = f32_fs.root_cluster;

    uint32_t cluster_size    = f32_fs.sectors_per_cluster * FAT32_SECTOR_SIZE;
    uint32_t current_cluster = dir_cluster;

    /*
- Start the loop by reading data of the directory cluster
     */
    while (1) {
        if (__fat32_read_cluster(current_cluster, buf) == STATUS_ERROR) {
            ERROR("[FAT32][UPDATE_DIRENT_SIZE]: could not read cluster\n");
            goto error_case;
        }

        /*
         * Cast the read info to a directory entry structure
         * and calculate how many entries fit in a cluster.
         */
        fat32_dirent_t *entries = (fat32_dirent_t *)buf;
        uint32_t max_entries    = cluster_size / FAT32_DIRENT_SIZE;

        /*
         * Loop over entries, check the assembled cluster against file_cluster,
         * and update size + write back to disk on match.
         */
        for (uint32_t i = 0; i < max_entries; i++) {
            if (dirent_cluster(&entries[i]) == file_cluster) {
                entries[i].size = new_size;
                if (__fat32_write_cluster(current_cluster, buf) == STATUS_ERROR) {
                    ERROR("[FAT32][UPDATE_DIRENT_SIZE]: Failed to write in the cluster.\n");
                    goto error_case;
                }
                kfree(buf);
                return STATUS_OK;
            }
        }

        /*
         * The target file entry was not in this directory cluster block.
         * Follow the chain link to fetch the next directory cluster block from the FAT.
         */
        uint32_t next = __fat32_next_cluster(current_cluster);
        if (next >= FAT32_CLUSTER_EOC_MIN) {
            ERROR("[FAT32][UPDATE_DIRENT_SIZE]: Next cluster was end of the chain.");
            goto error_case;
        }

        current_cluster = next;
    }

error_case:
    kfree(buf);
    return STATUS_ERROR;
} // update_dir_size

/**
 * fat32_create_dirent() - Creates directory entry.
 *
 * @dir_cluster:      starting directory cluster
 * @entry_name:       entry name or path
 * @entry_attributes: attributes of the entry (folder, file, etc.)
 *
 * Description:
 * Creates a directory entry in @dir_cluster if no matching directory exists,
 * allocating a new cluster chain if needed.
 *
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_create_dirent(uint32_t dir_cluster, const char *entry_name, uint32_t entry_attributes) {
    uint8_t *buf = __fat32_allocate_buffer();
    if (buf == INVALID_BUFFER)
        return STATUS_ERROR;

    uint32_t current_cluster = dir_cluster;
    const char *name_ptr     = entry_name;
    uint8_t name83[11];

    // A convenient function even though we are not walking path; strips '/' and formats 8.3
    if (__fat32_walk_dir_path(&name_ptr, name83) == STATUS_ERROR) {
        ERROR("[FAT32][MKDIR]: Could not format name. Aborting\n");
        goto error_case;
    }

    while (1) {
        if (__fat32_read_cluster(current_cluster, buf) == STATUS_ERROR) {
            ERROR("[FAT32][MKDIR]: Could not read cluster. Aborting\n");
            goto error_case;
        }

        fat32_dirent_t *entries = (fat32_dirent_t *)buf;
        uint32_t max_entries    = __fat32_calculate_max_dir_entries();

        for (uint32_t i = 0; i < max_entries; i++) {
            if (is_free_slot(&entries[i]))
                continue;

            if (memcmp(name83, entries[i].name, 11) == 0 &&
                (entries[i].attributes & FAT32_ATTR_DIRECTORY)) {
                DEBUG_FAT32("[FAT32][MKDIR]: Dir exist %s\n", entries[i].name);
                kfree(buf);
                return STATUS_OK;
            }
        }

        for (uint32_t i = 0; i < max_entries; i++) {
            if (!is_free_slot(&entries[i]))
                continue;

            uint32_t new_cluster = __fat32_alloc_cluster();
            if (new_cluster == INVALID_CLUSTER) {
                ERROR("[FAT32][MKDIR]: failed to allocate new cluster\n");
                goto error_case;
            }

            if (__fat32_set_cluster(new_cluster, FAT32_CLUSTER_EOC) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIR]: failed to set cluster as EOC\n");
                goto error_case;
            }

            memcpy(entries[i].name, name83, 11);
            memset(entries[i].reserved, 0, sizeof(entries[i].reserved));
            entries[i].cluster_low  = new_cluster & 0xFFFF;
            entries[i].cluster_high = (new_cluster >> 16) & 0xFFFF;
            entries[i].attributes   = entry_attributes;
            entries[i].size         = 0;
            entries[i].time         = 0;
            entries[i].date         = 0;

            if (__fat32_write_cluster(current_cluster, buf) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIR]: Failed to write directory entry to disk\n");
                goto error_case;
            }

            // Wipe buffer empty and then format cluster to be empty
            memset(buf, 0, f32_fs.sectors_per_cluster * FAT32_SECTOR_SIZE);
            if (__fat32_write_cluster(new_cluster, buf) == STATUS_ERROR) {
                ERROR("[FAT32][MKDIR]: Failed to format cluster on the disk\n");
                goto error_case;
            }

            kfree(buf);
            return STATUS_OK;
        }

        uint32_t next = __fat32_next_cluster(current_cluster);
        if (next >= FAT32_CLUSTER_EOC_MIN) {
            next = __fat32_link_cluster_chain(current_cluster);
            if (next == INVALID_CLUSTER)
                goto error_case;
        }

        current_cluster = next;
    }

error_case:
    kfree(buf);
    return STATUS_ERROR;
}

/**
 * fat32_delete_dirent() - Clears entries in a cluster chain and removes parent dirent.
 *
 * @target_cluster: starting cluster of the entry to clear
 * @parent_cluster: directory cluster containing the parent entry
 *
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_delete_dirent(uint32_t target_cluster, uint32_t parent_cluster) {
    uint32_t current_cluster = target_cluster;
    uint8_t *buf             = __fat32_allocate_buffer();
    if (buf == INVALID_BUFFER)
        return STATUS_ERROR;

    while (1) {
        if (__fat32_read_cluster(current_cluster, buf) == STATUS_ERROR) {
            ERROR("[FAT32][DELETE_DIRENT]: There was error with reading the clusters data\n");
            goto error_case;
        }

        fat32_dirent_t *entries = (fat32_dirent_t *)buf;
        uint32_t max_entries    = __fat32_calculate_max_dir_entries();

        for (uint32_t i = 0; i < max_entries; i++) {
            entries[i].name[0] = FAT32_DIRENT_FREE;
        }

        if (__fat32_write_cluster(current_cluster, buf) == STATUS_ERROR) {
            ERROR("Failed to write changes to disk\n");
            goto error_case;
        }

        uint32_t next_cluster = __fat32_next_cluster(current_cluster);
        if (next_cluster >= FAT32_CLUSTER_EOC_MIN)
            break;

        current_cluster = next_cluster;
    }

    if (__fat32_read_cluster(parent_cluster, buf) == STATUS_ERROR) {
        ERROR("[FAT32][DELETE_DIRENT]: There was error with reading the clusters data\n");
        goto error_case;
    }

    fat32_dirent_t *entries = (fat32_dirent_t *)buf;
    uint32_t max_entries    = __fat32_calculate_max_dir_entries();

    for (uint32_t i = 0; i < max_entries; i++) {
        if (dirent_cluster(&entries[i]) == target_cluster) {
            entries[i].name[0] = FAT32_DIRENT_FREE;
            if (__fat32_write_cluster(parent_cluster, buf) == STATUS_ERROR) {
                ERROR("Failed to write changes to disk\n");
                goto error_case;
            }
            break;
        }
    }

    kfree(buf);
    return STATUS_OK;

error_case:
    kfree(buf);
    return STATUS_ERROR;
}
