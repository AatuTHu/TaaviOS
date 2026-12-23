#include "ata.h"
#include "config.h"
#include "fat32.h"
#include "klog.h"
#include <stdint.h>

fat32_fs_t f32_fs;

static int parse_and_format_segment(const char *path, char *segment, uint8_t *name83, uint8_t *path_advanced) {
    uint8_t index = 0;

    while (index < 12) {
        if (path[index] == '\0' || path[index] == '/') {
            break;
        }
        segment[index] = path[index];
        index++;
    }
    segment[index] = '\0';

    *path_advanced = index;

    if (__fat32_format_83(segment, name83) == STATUS_ERROR) {
        ERROR("[FAT32][FIND_CLUSTER]: was Unable to format the filename\n");
        return STATUS_ERROR;
    }

    return STATUS_OK;
}

/**
 * __fat32_find_dirent() - Finds the specific dirent at the end of the path.
 * @start_cluster: from where to start looking
 * @path:        holds the route of the file
 * @dirents_array: array where to store found dirents
 * @dirents_length: out param; amount of dirents added
 * @dirents_cap: max entries that can be added to dirents
 *
 * Description:
 * Searches for a file using the given path. Deconstructs the path into segments
 * and gontinues to next directory by using those segments if the file was not
 * found sooner. Every time a segment is found the function stores the found segment info to dirents_array.
 *
 * context: To store every found dirent helps with cwd
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_find_dirent(uint32_t start_cluster, const char *path, raw_dirents_t *dirents_array, uint32_t *dirents_length, uint32_t dirents_cap) {

    if (path == NULL || dirents_array == NULL || dirents_length == NULL || dirents_cap == 0) {
        ERROR("[FAT32][FIND_CLUSTER]: Given path was invalid\n");
        return STATUS_ERROR;
    }

    uint32_t current_cluster = start_cluster;
    uint32_t found_cluster = 0, found_size = 0, count = 0;
    uint8_t found_attr = 0;
    uint8_t name83[11];

    if (path[0] == '/')
        path++;

    while (*path) {
        char segment[13];
        uint8_t advanced = 0;

        if (parse_and_format_segment(path, segment, name83, &advanced) == STATUS_ERROR) {
            ERROR("[FAT32][FIND_DIRENT]: Failed to parse and format segment\n");
            return STATUS_ERROR;
        }

        path += advanced;

        if (__fat32_search_dir(current_cluster, name83,
                               &found_cluster, &found_size,
                               &found_attr) == STATUS_ERROR) {
            ERROR("[FAT32][FIND_DIRENT]: Unable to find the directory\n");
            return STATUS_ERROR;
        }

        if (count >= dirents_cap) {
            ERROR("[FAT32][FIND_DIRENT]: Given array was too small\n");
            return STATUS_BTS;
        }

        size_t name_cap = sizeof(dirents_array[count].name);
        size_t seg_len  = strlen(segment);
        if (seg_len >= name_cap) {
            seg_len = name_cap - 1;
        }
        memset(dirents_array[count].name, 0, name_cap);
        memcpy(dirents_array[count].name, segment, seg_len);
        dirents_array[count].name[seg_len]  = '\0';

        dirents_array[count].size           = found_size;
        dirents_array[count].attributes     = found_attr;
        dirents_array[count].base_cluster   = found_cluster;
        dirents_array[count].parent_cluster = (current_cluster == 0) ? f32_fs.root_cluster : current_cluster;
        count++;

        if (*path == '\0') {
            *dirents_length = count;
            return STATUS_OK;
        }
        if (path[0] == '/')
            path++;
        current_cluster = found_cluster;
    }

    return STATUS_ERROR;
}

/**
 * __fat32_find_cluster() - Finds the specific file.
 *
 * @path:        holds the route of the file
 * @out_base_cluster: after the function this should hold the root cluster of the file
 * @out_parent_cluster: on success this hold the files directory cluster
 * @out_dirent_name: function stores the last segment from the path here
 * @out_size:
 * @out_attr:
 *
 * Description:
 * Searches for a file using the given path. Deconstructs the path into segments
 * and gontinues to next directory by using those segments if the file was not
 * found sooner.
 *
 * Return: STATUS_ERROR || STATUS_OK.
 */
int fat32_find_cluster(uint32_t start_cluster, const char *path, uint32_t *out_base_cluster, uint32_t *out_parent_cluster, uint32_t *out_size,
                       char *out_dirent_name, uint8_t *out_attr) {

    if (path == NULL) {
        ERROR("[FAT32][FIND_CLUSTER]: Given path was invalid\n");
        return STATUS_ERROR;
    }

    uint32_t current_directory_cluster = start_cluster;
    uint32_t found_cluster, found_size;
    uint8_t found_attr, name83[11];

    // if the first index of copied path is a forward slash we skip it by
    // advancing the pointer This is because the inner loop would brake at the
    // first iteration
    if (path[0] == '/')
        path++;

    while (*path) {
        char segment[13];
        uint8_t advanced = 0;

        if (parse_and_format_segment(path, segment, name83, &advanced) == STATUS_ERROR) {
            ERROR("[FAT32][FIND_DIRENT]: Failed to parse and format segment\n");
            return STATUS_ERROR;
        }

        path += advanced;

        // Search the current directory cluster for the formatted 8.3 name
        if (__fat32_search_dir(current_directory_cluster, name83,
                               &found_cluster, &found_size,
                               &found_attr) == STATUS_ERROR) {
            ERROR("[FAT32][FIND_CLUSTER]: Unable to find the directory\n");
            return STATUS_ERROR;
        }

        // if the path is now pointing to a value '\0' we have
        // reached the end of the path and found what we were looking for.
        // however if it is a forward slash advance by one and mask the
        // attributes to see that it is a directory and not a file
        if (*path == '\0') {
            memcpy(out_dirent_name, segment, strlen(segment));
            out_dirent_name[strlen(segment)] = '\0';
            *out_base_cluster                = found_cluster;
            *out_size                        = found_size;
            *out_attr                        = found_attr;
            *out_parent_cluster              = (current_directory_cluster == 0) ? f32_fs.root_cluster : current_directory_cluster;
            DEBUG_FAT32("[FAT32][FIND_CLUSTER]: Directory cluster found: %d\n", *out_base_cluster);
            DEBUG_FAT32("[FAT32][FIND_CLUSTER]: Size: %d\n", *out_size);
            DEBUG_FAT32("[FAT32][FIND_CLUSTER]: last segment: %s\n", out_dirent_name);
            return STATUS_OK;
        }
        if (path[0] == '/')
            path++;
        // See if directory bit is present
        if (!(found_attr & FAT32_ATTR_DIRECTORY)) {
            ERROR("[FAT32][FIND_CLUSTER]: Found invalid attributes\n");
            return STATUS_ERROR;
        }
        // step further in to a subdirectory
        current_directory_cluster = found_cluster;
    }

    return STATUS_ERROR;
}

// constucts a fat table of from the partition lba
int fat32_init(ata_drive_t *drive, uint32_t partition_lba) {
    uint8_t buf[FAT32_SECTOR_SIZE];
    ata_read_sector(drive, partition_lba, buf);
    const fat32_bpb_t *bpb = (fat32_bpb_t *)buf;

    if (bpb->bytes_per_sector != FAT32_SECTOR_SIZE) {
        DEBUG_FAT32("[FAT32][INIT]: bytes_pre_sector lower than 512. Is: %d\n", bpb->bytes_per_sector);
    }

    f32_fs.drive                  = drive;
    f32_fs.partition_lba          = partition_lba;
    f32_fs.fat_start              = partition_lba + bpb->reserved_sectors;
    f32_fs.data_start             = f32_fs.fat_start + (bpb->fat_count * bpb->sectors_per_fat);
    f32_fs.root_cluster           = bpb->root_cluster;
    f32_fs.sectors_per_cluster    = bpb->sectors_per_cluster;
    f32_fs.bytes_per_sector       = bpb->bytes_per_sector;
    f32_fs.fat_count              = bpb->fat_count;
    f32_fs.sectors_per_fat        = bpb->sectors_per_fat;
    f32_fs.last_allocated_cluster = 0;
    uint32_t data_sectors         = bpb->total_sectors_32 - bpb->reserved_sectors -
                                    (bpb->fat_count * bpb->sectors_per_fat);
    f32_fs.maximum_cluster_size   = (data_sectors / bpb->sectors_per_cluster) +
                                    2;

    DEBUG_FAT32("[FAT32][INIT]: partition_lba: %d\n", f32_fs.partition_lba);
    DEBUG_FAT32("[FAT32][INIT]: fat_start: %d\n", f32_fs.fat_start);
    DEBUG_FAT32("[FAT32][INIT]: data_start: %d\n", f32_fs.data_start);
    DEBUG_FAT32("[FAT32][INIT]: root_cluster: %d\n", f32_fs.root_cluster);
    DEBUG_FAT32("[FAT32][INIT]: sectors_per_cluster: %d\n", f32_fs.sectors_per_cluster);
    DEBUG_FAT32("[FAT32][INIT]: bytes_per_sector: %d\n", f32_fs.bytes_per_sector);
    DEBUG_FAT32("[FAT32][INIT]: fat_count: %d\n", f32_fs.fat_count);
    DEBUG_FAT32("[FAT32][INIT]: sectors_per_fat %d\n", f32_fs.sectors_per_fat);
    DEBUG_FAT32("[FAT32][INIT]: maximum cluster size: %d\n", f32_fs.maximum_cluster_size);

    return STATUS_OK;
} // init
