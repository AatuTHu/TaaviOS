#ifndef CPU_H
#define CPU_H

#include "config.h"
#include "kernel.h"
#include "paging.h"
#include "tss.h"
#include <stdint.h>

struct sched_info {
    int current_pid;
    int prev_pid;
    int idle_pid;
    int high_prio_pick_count;
    uint8_t scheduler_on;
    page_directory_t *current_dir;
};

struct core_t {
    struct core_t *self;
    struct sched_info sched;
    struct tss_t tss;
    uint64_t kernel_stack;
    volatile uint64_t ticks;
    uint32_t core_interrupt_interval;
    uint32_t processor_id;
    uint32_t lapic_id;
    volatile uint32_t online;
    uint8_t df_stack[4096] __attribute__((aligned(16)));
};

extern uint8_t bsp_lapic_id;
extern uint8_t cpu_count;
extern struct core_t cores[ACPI_MAX_CPUS];

void fill_cpu_struct(struct limine_mp_response *info);
struct core_t *this_core(void);

#endif
