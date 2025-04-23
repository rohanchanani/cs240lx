// use after free.
#include "rpi.h"
#include "ckalloc.h"

void notmain(void) {
    printk("test4: use after free\n");

    enum { N = 6 };
    int *twelve = ckalloc(4*12);
    for (int i=0; i<12; i++) {
    	twelve[i] = i;
	assert(!ck_heap_errors());
    }
    trace("corrupting [%p] at offset %d [%p]\n", twelve, -4, &twelve[-1]);
    twelve[-1] = -1;
    if(ck_heap_errors() != 1)
        panic("invalid error count!\n");
    else
        trace("SUCCESS found error\n");
}
