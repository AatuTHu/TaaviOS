#include "task.h"
#include "config.h"
#include "klog.h"
#include "kmalloc.h"
#include "kstring.h"
#include "spinlock.h"
#include "vmm.h"
#include <stdint.h>

static spinlock_t task_lock = SPINLOCK_INIT("task");

/*
 * Task
 * Design & Implementation: A.H, 2026
 */

task_t *task_table[MAX_TASKS];

static void task_fill_context(task_t *task, uintptr_t entry) {
#if defined(__x86_64__)
    task->context.rip = entry; // Begining of the task like the main function
    task->context.rsp = task->task_mode == USER_TASK
                            ? USER_STACK_TOP + USER_STACK_SIZE
                            : task->kernel_stack;
    task->context.rbp = 0;
#else
    task->context.eip     = entry; // Begining of the task like the main function
    task->context.useresp = task->task_mode == USER_TASK
                                ? USER_STACK_TOP + USER_STACK_SIZE
                                : task->kernel_stack;
    task->context.ebp     = task->context.useresp;
    task->context.esp     = task->context.useresp;

#endif

    task->context.cs     = task->task_mode == USER_TASK ? SEG_USER_CODE : SEG_KERNEL_CODE;
    task->context.ss     = task->task_mode == USER_TASK ? SEG_USER_DATA : SEG_KERNEL_DATA;
    task->context.eflags = EFLAGS_DEFAULT;
}

/**
 * task_create - when creating something that the scheduler can run.
 * @reserved_pid: explaines below.
 * @entry:  entry address of the task. Where to start running excecution.
 * @heap_start: first free address after the program header.
 * @name: -
 * @page_dir: page_dir that contains the program. Loaded by elf
 * @task_mode: specifies is the task is a kernel task or a userspace task.
 *
 * Description:
 * First we see that the page_dir is provided and then we either find a slot form the task table
 * that is not yet used the slot index will also be the pid. Or we use the reserved_pid as pid and
 * index to the table.
 *
 * After that we reserve heap memory for the task and then allocate a user stack
 * for it if is a user task. User task means that the task runs in ring 3. Kernel task means that
 * the task runs in ring 0 so it does not need a userstack. After that we allocate a kernel stack for the task.
 *
 * Then because we want to at some point allocate a pixel buffer region to the page
 * directory we move the heap start addr forward by a size of 1920*1080*bps. This way dont have to
 * move the heap when resizing the pixel buffer.
 *
 * then we set the basics. Kernel tasks start with a state of sleeping because that is their natural
 * state. We use sleeping so that they can be distinquised from userspace blocked.
 *
 *
 * Context: Why was it made, when to call it.
 * Return: STATUS_OK || STATUS_ERROR.
 */
task_t *__task_create(int reserved_pid, uint64_t entry, uint64_t heap_start, const char *name,
                      page_directory_t *page_dir, uint8_t task_mode) {

    if (page_dir == NULL) {
        return NULL;
    }

    int slot = -1;

    if (reserved_pid != -1) {
        slot = reserved_pid;
    } else {
        for (int i = 0; i < MAX_TASKS; i++) {
            if (task_table[i] == NULL) {
                slot = i;
                break;
            }
        }
    }

    if (slot == -1)
        return NULL;

    task_t *task = (task_t *)kmalloc(sizeof(task_t));

    if (task == NULL)
        return NULL;

    if (task_mode == USER_TASK) {
        if (vmm_alloc(page_dir, USER_STACK_TOP, USER_STACK_SIZE, PAGE_USER_RW) == STATUS_ERROR) {
            kfree(task);
            return NULL;
        }
    }

    uintptr_t kernel_stack = 0;
    if (vmm_alloc_kstack(&kernel_stack) == STATUS_ERROR) {
        kfree(task);
        return NULL;
    }

    if (kernel_stack == 0) {
        return NULL;
    }

    uintptr_t heap_addr = heap_start + PIXEL_BUFFER_SIZE_1080P;
    uintptr_t pixaddr   = heap_addr - PIXEL_BUFFER_SIZE_1080P;

    memset(&task->context, 0, sizeof(struct registers));

    task->pid      = slot;
    task->state    = task_mode == USER_TASK ? TASK_BLOCKED : TASK_SLEEPING;
    task->page_dir = page_dir;
    task->started  = 0;
    task->is_idle  = 0;
    task->on_core  = 0;

    strncpy(task->name, name, sizeof(task->name));
    task->name[TASK_NAME_LENGTH - 1] = '\0';
    task->kernel_stack               = kernel_stack;
    task->priority                   = task_mode == USER_TASK ? PRIORITY_NORMAL : PRIORITY_LOW;
    task->heap_start                 = heap_addr;
    task->heap_end                   = task->heap_start;
    task->pixaddr                    = pixaddr;
    task->task_mode                  = task_mode; // can be usefull later? itwas t: Aatu - 21.6.2026

    task_fill_context(task, entry);

    task_table[slot] = task;

    return task;
}

/**
 * task_destroy - Used to complitery tear down the task.
 * @task: pointer to the task struct.
 *
 * Description:
 * First if the task is userspace task we give the pointer to the page directory to the function
 * vmm_free_user_space that frees all the reserved pages it was using. After that we do the same for
 * the kernel stack of the task and finally free the task itself also. Nulling from task_table is
 * left for the reaper.
 *
 * Return: STATUS_OK || STATUS_ERROR.
 */
int task_destroy(task_t *task) {
    if (task == NULL) {
        return STATUS_ERROR;
    }

    DEBUG_TASK("[TASK]: Attempting to destroy given task\n");
    if (task->task_mode == USER_TASK) {
        if (vmm_free_user_space(task->page_dir) == STATUS_ERROR) {
            ERROR("[TASK]: Failed to free virtual page directory\n");
            return STATUS_ERROR;
        }
    }

    if (vmm_free_kstack(task->kernel_stack) == STATUS_ERROR) {
        ERROR("[TASK]: Failed to free kernel stack\n");
        return STATUS_ERROR;
    }

    kfree(task);
    DEBUG_TASK("[TASK]: Task destroyed\n");
    return STATUS_OK;
}

// lock
task_t *task_create(int reserved_pid, uintptr_t entry, uintptr_t heap_start, const char *name,
                    page_directory_t *page_dir, uint8_t task_mode) {
    uintptr_t flags = spin_lock_disable_all_intr(&task_lock);
    task_t *task    = __task_create(reserved_pid, entry, heap_start, name, page_dir, task_mode);
    spin_unlock_restore_all_intr(&task_lock, flags);
    return task;
}

task_t *task_get(uint32_t index) {
    if (index >= MAX_TASKS) {
        return NULL;
    }
    return task_table[index];
}

#if defined(__i686__)
/**
 * task_sync_kernel_entries_to_all_tasks - when you edit kernel page directory.
 *
 * Description:
 * This function copies kernel directory to every tasks directory.
 * It loops over the MAX_TASKS count to get a tasks with the given index.
 * then it checks if the task is eligible for a sync. After that it memcpies
 * the kernel directory upper indexes to tasks page directory,
 *
 * Context: This was made because I wanted a growable heap and not start with max ram size.
 * And because altering kernel directory is not automatically visible to tasks you have to
 * sync the changes to tasks.
 *
 */
void task_sync_kernel_entries_to_all_tasks() {
    for (int i = 0; i < MAX_TASKS; i++) {
        task_t *task = task_get(i);

        if (task == NULL)
            continue;
        if (task->state == TASK_DEAD)
            continue;
        if (task->page_dir == NULL)
            continue;
        if (task->page_dir == &kernel_page_dir)
            continue;

        memcpy(&(*task->page_dir)[KERNEL_PD_INDEX_START],
               &kernel_page_dir[KERNEL_PD_INDEX_START],
               KERNEL_PD_ENTRIES * sizeof(uint32_t));
    }
}

#endif
