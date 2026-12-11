### TODO

BOTH
- [30-70%] NO MAGIC NUMBERS
- [x] a way of switching active tasks. For example from one shell to another
- [x] Shell -> ring 0 -> sys_read -> fs_task -> fat32 -> save result -> wake shell -> shell collects -> prints to screen in ring 3
- [x] test functions? (cppcheck for now).
- [x] GUI
- [x] Draw "vuokaavio" to your own notepad
- [x] GUI master window management table.
- [x] fs task to create the virtual directory (sys_info/tasks, idle-cycle-refreshed static cache)
- [x] sys_caw and sys_conwi merged into single system call (sys_wi)
- [x] sys_wi operation to draw image/sprite from ring 3 (blit user space buffer to window)
- [x] User space needs malloc/alloc
- [50%] GUI scroll screen up and down
- [x] left and right working Shell arrow traversal
- [ ] Blinking cursor
- [ ] fs_int more complex file system management.
- [ ] First real text editor
- [x] Virtual tasks return adds random chars at the end of the list
- [might not be needed?] Batch render operations. (Many requests on one sys call)
- [x] refresh section and set cursor to original state
- [x] render.h abstractions to stand so that it doesn't have to be included.
- [not needed?] rework gui to handle multiple requests before blankie protocol.
- [ ] small self made assembler
- [ ] system doctor clerk
- [ ] calculate section based on x and y so that keys are not needed
- [x] get_dents should expose more than just the name? Attributes, size for example
- [ ] apps launcher?
- [ ] scheduler super priority protocol?
- [X] Nothing stops from writing to directory. Directories should not be able to be opened/closed/written to?
- [x] FAT32 delete dir/file.
- [ ] /GUI_CLERK/ <- No. Opcode <-NO. Fs_clerk opcode list with predefined code in buffer to receive screen info like resolution, other windows width/height/x/y
- [X] GUI_CLERK change the blueprint_t to window_t. Changed to pixels_t
- [98%?] Change all places where clerks are called 'task' to 'clerk'
- [ ] Add comment blocks
- [ ] Gui delete has unnecessary buffer clean
- [X] Ledger collect doesn't handle failed req cases
- [X] DOCs gui tests should not do actual drawing to screen
- [ ] DOC synchronise kernel directory if dirty to all tasks.
- [X] Port as much as possible from 32bit so that both can use the same code
- [X] Scheduler & task & syscall to common/ ?
- [ ] Each core should have the same idle task, but each should create their own idle stack and frame.
- [X] Graphics operations like draw_text, scroll, draw sprite moved to ring 3
- [ ] Rename reaper to administrator clerk
- [ ] Move exec as one of administrators opcodes.
- [X] Gui opcode to set refresh rate for program window.
- [ ] Thread table for each task that other cores can run along side the main thread
- [ ] 'pipes'
- [ ] Remove keyboard foreground operator thingy
- [ ] Add compositor task that decides where windows land and who has the keyboard

64BIT

- [x] BOOT VIA LIMINE & COLLECT INFORMATION
- [X] GDT
- [X] IDT
- [X] TSS
- [X] ISR
- [X] APIC
- [X] PAGING
- [X] HEAP
- [X] TASKS
- [X] SYSCALLS
- [X] SCHED (bsp only)
- [X] MICROLITHIC ARCH
- [Maybe done] Spinlock everything
- [X] Schedule with smp

