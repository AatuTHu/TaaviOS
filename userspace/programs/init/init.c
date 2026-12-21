#include "op_sy.h"
#include "shared.h"
#include "sys_calls.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void main(void) {

    if (sys_ioctl(TEST, FS, true) != 0) {
        return;
    }

    if (exec("/sysbin/shell") != 0)
        return;

    sys_yield();

    // if (exec("/sysbin/teditor") != 0)
    //     return;

    sys_yield();

    if (exec("/sysbin/fs_int") != 0)
        return;
    sys_yield();
}
