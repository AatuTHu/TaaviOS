#include "kmalloc.h"
#include "config.h"
#include "klog.h"
#include "kstring.h"
#include "spinlock.h"
#include "vmm.h"
#include <stddef.h>
#if defined(__i386__) || defined(__i686__)
#include "task.h"
#endif
#include <stdint.h>

/**
 * Heap allocator
 * Design & Implementation:
 * Inspiration from osdev & countless other osdev projects
 * @author: A.H, 2026
 */

static spinlock_t heap_lock      = SPINLOCK_INIT("heap");
static block_header_t *free_list = NULL;
static uintptr_t remaining_heap_size;
static uintptr_t current_heap_ceiling = 0;

static void update_remaining_heap_size() {
    size_t total_free             = 0;
    const block_header_t *current = free_list;
    while (current != NULL) {
        total_free += sizeof(block_header_t) + current->size;
        current = current->next;
    }
    remaining_heap_size = total_free;
    // DEBUG_KMALLOC("[KMALLOC][REMAINING_HEAP_SIZE]: Remaining heap size: %d\n", remaining_heap_size);
}

int kmalloc_init(void *heap_start, uintptr_t heap_size) {

    if (heap_start == NULL || heap_size == 0) {
        return STATUS_ERROR;
    }

    DEBUG_KMALLOC("[KMALLOC]: Initializing kmalloc with heap_start: 0x%x\n", heap_start);
    DEBUG_KMALLOC("[KMALLOC]: Heap_size: %d\n", heap_size);

#if defined(__x86_64__)
    if (vmm_alloc(&kernel_page_dir, (uintptr_t)heap_start, heap_size,
                  PAGE_PRESENT | PAGE_RW | PAGE_NX) == STATUS_ERROR) {
        ERROR("[KMALLOC]: Failed to map space for heap memroy\n");
        return STATUS_ERROR;
    }
#else
    if (vmm_alloc(&kernel_page_dir, (uintptr_t)heap_start, heap_size,
                  PAGE_PRESENT | PAGE_RW) == STATUS_ERROR) {
        ERROR("[KMALLOC]: Failed to map space for heap memroy\n");
        return STATUS_ERROR;
    }
#endif

    free_list            = (block_header_t *)heap_start;
    free_list->size      = (heap_size - sizeof(block_header_t));
    free_list->magic     = HEAP_MAGIC;
    free_list->next      = NULL;
    current_heap_ceiling = (uintptr_t)heap_start + heap_size;
    DEBUG_KMALLOC("[KMALLOC]: current heap ceiling: 0x%x\n", current_heap_ceiling);
    update_remaining_heap_size();
    return STATUS_OK;
}

static int __merge() {
    block_header_t *current = free_list;
    while (current != NULL && current->next != NULL) {
        if (current->next->magic != HEAP_MAGIC) {
            ERROR("[KMALLOC][MERGE]: Corrupted block magic in free list at 0x%x\n", current->next);
            return STATUS_ERROR;
        }

        if ((block_header_t *)((uint8_t *)current + sizeof(block_header_t) + current->size) == current->next) {
            //  DEBUG_KMALLOC("[KMALLOC][MERGE]: Merging blocks at 0x%x and 0x%x\n", current, current->next);
            current->size += sizeof(block_header_t) + current->next->size;
            //  DEBUG_KMALLOC("[KMALLOC][MERGE]: Currents size after merge: %d\n", current->size);

            current->next = current->next->next;
        } else {
            current = current->next;
        }
    }
    update_remaining_heap_size();
    return STATUS_OK;
}

int __kfree(void *ptr) {

    //   DEBUG_KMALLOC("[KMALLOC][FREE]: Freeing at 0x%x\n", ptr);
    block_header_t *addr =
        (block_header_t *)((uint8_t *)ptr - sizeof(block_header_t));
    if (addr->magic != HEAP_MAGIC) {
        ERROR("[KMALLOC][FREE]: Invalid magic at 0x%x — expected 0x%x\n", addr,
              HEAP_MAGIC);
        return STATUS_ERROR;
    } else {
        block_header_t *prev    = NULL;
        block_header_t *current = free_list;

        while (current != NULL && current < addr) {
            prev    = current;
            current = current->next;
        }

        if (current == addr) {
            ERROR("[KMALLOC][FREE]: Double free detected at 0x%x\n", ptr);
            return STATUS_ERROR;
        }

        addr->next = current;
        if (prev == NULL) {
            free_list = addr;
        } else {
            prev->next = addr;
        }
        //   DEBUG_KMALLOC("[KMALLOC][FREE]: Block returned to free list, merging\n");
        if (__merge() == STATUS_ERROR) {
            return STATUS_ERROR;
        }
    }
    return STATUS_OK;
}

void *__kmalloc(uintptr_t size) {

    // DEBUG_KMALLOC("[KMALLOC][ALLOC]: Allocating %d bytes\n", size);
    block_header_t *current = free_list;
    block_header_t *prev    = NULL;

    while (1) {
        while (current != NULL) {
            if (current->size >= size) {
                if (current->size >= size + sizeof(block_header_t) + 1) {
                    block_header_t *split_block =
                        (block_header_t *)((uint8_t *)current +
                                           sizeof(block_header_t) + size);
                    split_block->size =
                        current->size - size - sizeof(block_header_t);
                    split_block->magic = HEAP_MAGIC;
                    split_block->next  = current->next;
                    current->size      = size;
                    current->next      = split_block;
                    //        DEBUG_KMALLOC("[KMALLOC][ALLOC]: Block split — new block at 0x%x size: %d\n", split_block, split_block->size);
                }
                if (prev == NULL) {
                    free_list = current->next;
                } else {
                    prev->next = current->next;
                }
                update_remaining_heap_size();
                //  DEBUG_KMALLOC("[KMALLOC][ALLOC]: Allocated at 0x%x\n", (uint8_t *)current + sizeof(block_header_t));

                return (void *)((uint8_t *)current + sizeof(block_header_t));
            }
            prev    = current;
            current = current->next;
        }
        // DEBUG_KMALLOC("\n[KMALLOC][ALLOC]: Size asked was bigger than remaining size. Drying to allocate more heap\n");
        size_t addition_size = (ADDITION_HEAP_PAGE_SIZE * PAGE_SIZE) * 2;
        if ((addition_size + current_heap_ceiling) > HEAP_CEIL) {
            ERROR("[KMALLOC][ALLOC]: Heap ceiling achieved. No more memory left to allocate.\n");
            break;
        }

#if defined(__x86_64__)
        if (vmm_alloc(&kernel_page_dir, current_heap_ceiling, addition_size, PAGE_PRESENT | PAGE_RW | PAGE_NX) == STATUS_ERROR) {
            ERROR("[KMALLOC][ALLOC]: Failed to allocate more virtual memory\n");
            break;
        }
#else
        if (vmm_alloc(&kernel_page_dir, current_heap_ceiling, addition_size, PAGE_PRESENT | PAGE_RW) == STATUS_ERROR) {
            ERROR("[KMALLOC][ALLOC]: Failed to allocate more virtual memory\n");
            break;
        }

        task_sync_kernel_entries_to_all_tasks();
#endif

        //  DEBUG_KMALLOC("[KMALLOC][ALLOC]: Allocation was successful\n");
        block_header_t *new_block = (block_header_t *)current_heap_ceiling;
        new_block->size           = addition_size - sizeof(block_header_t);
        new_block->magic          = HEAP_MAGIC;
        new_block->next           = NULL;
        __kfree((void *)((uint8_t *)new_block + sizeof(block_header_t)));

        current_heap_ceiling += addition_size;
        current = free_list;
        prev    = NULL;

        //   DEBUG_KMALLOC("[KMALLOC][ALLOC]: heap size: %d\n", free_list->size);
        //  DEBUG_KMALLOC("[KMALLOC][ALLOC]: current heap ceiling: 0x%x\n\n", current_heap_ceiling);
        update_remaining_heap_size();
    }

    ERROR("[KMALLOC][ALLOC]: Out of heap memory!\n");

    return NULL;
}

static void *__krealloc(void *ptr, uintptr_t size) {

    block_header_t *b_ptr = (block_header_t *)ptr;

    if (b_ptr->size == size) {
        return ptr;
    }

    void *temp_ptr = __kmalloc(size);

    if (temp_ptr == NULL) {
        ERROR("[KREALLOC]: Could not allocate new poiner\n");
        return NULL;
    }
    int copy_size = size < b_ptr->size ? size : b_ptr->size;
    memcpy(temp_ptr, ptr, copy_size);
    DEBUG_KMALLOC("[KREALLOC]: Old pointer freed from: 0x%x\n", ptr);
    __kfree(ptr);
    DEBUG_KMALLOC("[KREALLOC]: New pointer allocated at: 0x%x\n", temp_ptr);
    return temp_ptr;
}

void *kmalloc(uintptr_t size) {

    if (size == 0) {
        ERROR("[KMALLOC][ALLOC]: Asked for size zero. Got null\n");
        return NULL;
    }
    uintptr_t flags = spin_lock_disable_all_intr(&heap_lock);
    void *res       = __kmalloc(size);
    spin_unlock_restore_all_intr(&heap_lock, flags);
    return res;
}

int kfree(void *ptr) {
    if (!ptr)
        return STATUS_ERROR;
    uintptr_t flags = spin_lock_disable_all_intr(&heap_lock);
    int res         = __kfree(ptr);
    spin_unlock_restore_all_intr(&heap_lock, flags);
    return res;
}

void *krealloc(void *ptr, uintptr_t size) {
    if (ptr == NULL) {
        return kmalloc(size);
    }

    if (size == 0) {
        kfree(ptr);
        return NULL;
    }

    uintptr_t flags = spin_lock_disable_all_intr(&heap_lock);
    void *res       = __krealloc(ptr, size);
    spin_unlock_restore_all_intr(&heap_lock, flags);
    return res;
}
