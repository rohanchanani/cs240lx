// use after free.
#include "rpi.h"
#include "ckalloc.h"

void notmain(void) {
    printk("test8: incorrectly allocated\n");

    enum { N = 6 };
    uint32_t *small_int = ckalloc(1);
    trace("corrupting [%p] at offset %d [%p]\n", small_int, 1, ((char *)small_int) + 1);
    *small_int = 0xdeadbeef;
    if(ck_heap_errors() != 1)
        panic("invalid error count!\n");
    else
        trace("SUCCESS found error\n");
}
