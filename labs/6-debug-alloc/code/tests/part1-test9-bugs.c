// use after free.
#include "rpi.h"
#include "ckalloc.h"

void notmain(void) {
    printk("test8: incorrectly allocated\n");

    enum { N = 6 };
    uint8_t *small_int = ckalloc(4*12);
    trace("corrupting [%p] at header. Should fail assertion\n", small_int);
    small_int[-1 * (REDZONE_NBYTES + 1)] = 0xff;
    ck_heap_errors();
    panic("SHOULD NOT REACH HERE\n");
}
