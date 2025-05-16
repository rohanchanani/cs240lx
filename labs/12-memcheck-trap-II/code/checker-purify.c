// engler: cs240lx: a sort-of purify checker: gives an error
// message if a load/store to a heap addres is:
//   - not within a legal block.
//   - to freed memory.
//
// uses the checking allocator (ckalloc).  for the moment
// just reboot on an error.
// 
// limits:
//   - does not check that its within the *correct*
//     legal block (can do this w/ replay).
//   - does not track anything about global or stack memory.
#include "memtrace.h"
#include "ckalloc.h"
#include "purify.h"
#include "sbrk-trap.h"
#include "memmap-default.h"

static int purify_quiet_p = 0;
void purify_yap_off(void) {
    purify_quiet_p = 1;
    memtrace_yap_off();
}
void purify_yap_on(void) {
    purify_quiet_p = 0;
    memtrace_yap_on();
}

// turn off trapping when we allocate.  Q: what if we 
// don't do this?
void *purify_alloc_raw(unsigned n, src_loc_t l) {
    memtrace_trap_disable();

        // if shadow memory: mark [p,p+n) as allocated
        unsigned *p = (ckalloc)(n, l);

    memtrace_trap_enable();
    return p;
}

// turn off trapping when we free.  Q: what if we 
// don't do this?
void purify_free_raw(void *p, src_loc_t l) {
    memtrace_trap_disable();

        // if shadow memory: mark [p,p+n) as free
        (ckfree)(p, l);

    memtrace_trap_enable();
}

static void purify_error(fault_ctx_t *f) {
    if (!purify_quiet_p) {
        hdr_t *block = ck_get_containing_blk((void *) f->addr);
        int state = block->state;
        block->state = ALLOCED; // mark as freed so we can check it.
        if (ck_ptr_in_block(block, (void *) f->addr)) {
            trace("ERROR: use after free at [pc=%x]: illegal %s to to [addr=%x] within freed block\n", f->pc, f->load_p ? "load" : "store", f->addr);
        } else {
            int offset = ck_illegal_offset(block, (void *) f->addr);
            trace("ERROR: illegal %s to to %s block at [pc=%x]: [addr=%x] is %d bytes %s legal mem (block size=%d)\n", f->load_p ? "load" : "store", state==FREED ? "FREED" : "allocated", f->pc, f->addr, offset, offset < 0 ? "before" : "after", block->nbytes_alloc);
        }
        block->state = state; // restore the state.
        hdr_print(block);
    }
    // reboot the system.
    clean_reboot();
}

static int purify_handler(void *data, fault_ctx_t *f) {
    if (!purify_quiet_p) {
        trace("[pc=%x]: %s to address %x\n", f->pc, f->load_p ? "load" : "store", f->addr);
    }
    if (!ck_ptr_is_alloced((void *) f->addr)) {
        purify_error(f);
    }
    return MEMTRACE_OK;
}

void purify_init(void) {
    memtrace_init(0, purify_handler, 0, dom_trap);
    memtrace_trap_enable();
    memtrace_yap_off();
}
