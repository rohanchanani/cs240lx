#include "rpi.h"
#include "mini-watch.h"
#include "full-except.h"

typedef struct {
    uint32_t    fault_pc;      // pc faulted at.
    regs_t      *regs;           // full set of registers.
} step_fault_t;

static inline step_fault_t
step_fault_mk(
    uint32_t fault_pc,
    regs_t *regs)
{
    return (step_fault_t) {
        .fault_pc = fault_pc,
        .regs = regs
    };
}

// step handler registered by the client.
//   - <data> is provided by the client and passed on each
//    handler invocation.
//   - <fault> describes the fault location.
typedef void (*step_handler_t)(void *data, step_fault_t *fault);

uint32_t bcr_get(int num) {
    switch (num) {
        case 0: return cp14_bcr0_get();
        case 1: return cp14_bcr1_get();
        case 2: return cp14_bcr2_get();
        case 3: return cp14_bcr3_get();
        case 4: return cp14_bcr4_get();
        case 5: return cp14_bcr5_get();
        default:
            panic("Invalid input: %d\n", num);
            return -1;
    }
}

void bcr_set(unsigned val, int num) {
    switch (num) {
        case 0: cp14_bcr0_set(val); break;
        case 1: cp14_bcr1_set(val); break;
        case 2: cp14_bcr2_set(val); break;
        case 3: cp14_bcr3_set(val); break;
        case 4: cp14_bcr4_set(val); break;
        case 5: cp14_bcr5_set(val); break;
        default:
            panic("Invalid input: %d\n", num);
    }
}

uint32_t bvr_get(int num) {
    switch (num) {
        case 0: return cp14_bvr0_get();
        case 1: return cp14_bvr1_get();
        case 2: return cp14_bvr2_get();
        case 3: return cp14_bvr3_get();
        case 4: return cp14_bvr4_get();
        case 5: return cp14_bvr5_get();
        default:
            panic("Invalid input: %d\n", num);
            return -1;
    }
}

void bvr_set(unsigned val, int num) {
    switch (num) {
        case 0: cp14_bvr0_set(val); break;
        case 1: cp14_bvr1_set(val); break;
        case 2: cp14_bvr2_set(val); break;
        case 3: cp14_bvr3_set(val); break;
        case 4: cp14_bvr4_set(val); break;
        case 5: cp14_bvr5_set(val); break;
        default:
            panic("Invalid input: %d\n", num);
    }
}

uint32_t wcr_get(int num) {
    switch (num) {
        case 0: return cp14_wcr0_get();
        case 1: return cp14_wcr1_get();
        default:
            panic("Invalid input: %d\n", num);
            return -1;
    }
}

void wcr_set(unsigned val, int num) {
    switch (num) {
        case 0: cp14_wcr0_set(val); break;
        case 1: cp14_wcr1_set(val); break;
        default:
            panic("Invalid input: %d\n", num);
    }
}

uint32_t wvr_get(int num) {
    switch (num) {
        case 0: return cp14_wvr0_get();
        case 1: return cp14_wvr1_get();
        default:
            panic("Invalid input: %d\n", num);
            return -1;
    }
}

void wvr_set(unsigned val, int num) {
    switch (num) {
        case 0: cp14_wvr0_set(val); break;
        case 1: cp14_wvr1_set(val); break;
        default:
            panic("Invalid input: %d\n", num);
    }
}

static inline int bcr_is_enabled(int num) {
    return bcr_get(num) & 1;
}
static inline void bcr_enable(int num) {
    bcr_set(bit_set(bcr_get(num),0), num);
}
static inline void bcr_disable(int num) {
    bcr_set(bcr_get(num)&(~1U), num);
}

static inline int wcr_is_enabled(int num) {
    return wcr_get(num) & 1;
}
static inline void wcr_enable(int num) {
    wcr_set(bit_set(wcr_get(num),0), num);
}
static inline void wcr_disable(int num) {
    wcr_set(wcr_get(num)&(~1U), num);
}

typedef struct {
    int available;
    uint32_t addr;
    step_handler_t handler;
    void* handler_data;
} break_t;

typedef struct {
    int available;
    uint32_t addr;
    watch_handler_t handler;
    void* handler_data;
} watch_t;

break_t brks[6];
watch_t watches[2];

static void watchpt_fault(regs_t *r) {
    // watchpt handler.
    if(was_brkpt_fault())
        panic("should only get debug faults!\n");
    if(!was_watchpt_fault())
        panic("should only get watchpoint faults!\n");

    // we get the fault *after* the read or write occurs and
    // the pc value is the next instruction that would run.
    // e.g., a store or a load to a non-pc value expect this
    // to be +4.    if they write to the pc can be anywhere.
    uint32_t pc = r->regs[15];

    // the actual instruction that caused watchpoint.  pc holds the
    // address of the next instruction.
    uint32_t fault_pc = watchpt_fault_pc();

    // currently we just expect it to be +4
    uint32_t expect_pc = pc-4;
    if(fault_pc != expect_pc)
        panic("exception fault pc=%p != watchpt_fault_pc() pc=%p\n",
            expect_pc, fault_pc);

    int point_idx = -1;
    for (int i=0; i<2; i++) {
    	if (watches[i].addr == cp15_far_get() && !watches[i].available) {
	    point_idx = i;
	}
    }
    if (point_idx==-1) {
    	panic("Not from active watchpoint\n");
    }

    watch_fault_t w = watch_fault_mk(fault_pc, (void *) cp15_far_get(), datafault_from_ld(), r);

    // disable the watchpoint.
    wcr_disable(point_idx);
    assert(!wcr_is_enabled(point_idx));

    watches[point_idx].handler(watches[point_idx].handler_data, &w);

    // in case they change the regs.
    switchto(w.regs);
}

static void brkpt_fault(regs_t *r) {
    // watchpt handler.
    if(was_watchpt_fault())
        panic("should only get debug faults!\n");
    if(!was_brkpt_fault())
        panic("should only get debug faults!\n");

    // we get the fault *after* the read or write occurs and
    // the pc value is the next instruction that would run.
    // e.g., a store or a load to a non-pc value expect this
    // to be +4.    if they write to the pc can be anywhere.
    uint32_t pc = r->regs[15];

    int point_idx = -1;
    for (int i=0; i<6; i++) {
        if (brks[i].addr == pc && !brks[i].available) {
            point_idx = i;
	    break;
        }
    }
    if (point_idx==-1) {
        panic("Not from active breakpoint\n");
    }

    // disable the brkpoint.
    bcr_disable(point_idx);
    assert(!bcr_is_enabled(point_idx));
    brks[point_idx].available = 1;

    step_fault_t f = step_fault_mk(pc, r);
    brks[point_idx].handler(brks[point_idx].handler_data, &f);

    // in case they change the regs.
    switchto(r);
}

void watch_init(void) {

    full_except_install(0);
    full_except_set_data_abort(watchpt_fault);
    cp14_enable();

    // just started, should not be enabled.
     
    for (int i=0; i<2; i++) {
    	watches[i].available = 1;
	assert(!wcr_is_enabled(i));
    }
}

void break_init(void) {


    full_except_install(0);
    full_except_set_prefetch(brkpt_fault);
    cp14_enable();
    //todo("setup the rest: <mismatch_fualt> for exception, cp14");

    // just started, should not be enabled.
    for (int i=0; i<6; i++) {
    	brks[i].available = 1;
	assert(!bcr_is_enabled(i));
    }
}

int brkpt_set(void *addr, step_handler_t h, void *data) {
    int found_idx = -1;
    for (int i=0; i<6; i++) {
    	if (brks[i].available) {
	    found_idx = i;
	}
	if (brks[i].addr==(uint32_t) addr) {
	    found_idx = i;
	    break;
	}
    }
    if (found_idx == -1) {
	trace("No breakpoints available\n");
    	return 0;
    }
    brks[found_idx].available = 0;
    brks[found_idx].addr = (uint32_t) addr;
    brks[found_idx].handler = h;
    brks[found_idx].handler_data = data;
    uint32_t b = 0;
    b = bits_set(b, 5, 8, 1<<((uint32_t) addr & 3U));
    b = bits_set(b, 1, 2, 3);
    b = bit_set(b, 0);
    if(!b)
        panic("must set b to the right bits\n");

    bcr_set(b, found_idx);
    bvr_set((uint32_t) addr & ~(3U), found_idx);
    prefetch_flush();
    assert(bcr_is_enabled(found_idx));
    return 1;

}

int brkpt_delete(void *addr) {
    int found_idx = -1;
    for (int i=0; i<6; i++) {
    	if (brks[i].addr == (uint32_t) addr) {
	     found_idx = i;
	     break;
	}
    }
    if (found_idx==-1) {
    	trace("Deleting breakpoint that doesn't exist");
	return 0;
    }
    bcr_disable(found_idx);
    prefetch_flush();
    brks[found_idx].available = 1;
    return 1;
}

int watchpt_set(void *addr, watch_handler_t h, void *data) {
    int found_idx = -1;
    for (int i=0; i<2; i++) {
        if (watches[i].available) {
            found_idx = i;
        }
        if (watches[i].addr==(uint32_t) addr) {
            found_idx = i;
            break;
        }
    }
    if (found_idx == -1) {
        trace("No watchpoints available\n");
        return 0;
    }
    watches[found_idx].available = 0;
    watches[found_idx].addr = (uint32_t) addr;
    watches[found_idx].handler = h;
    watches[found_idx].handler_data = data;
    uint32_t b = 0;

    //Hit on target address
    b = bits_set(b, 5, 8, 1<<((uint32_t) addr & 3U));

    //Hit on loads and stores
    b = bits_set(b, 3, 4, 3);

    //User and privileged mode
    b = bits_set(b, 1, 2, 3);

    //Enable
    b = bit_set(b, 0);

    if(!b)
        panic("set b to the right bits for wcr0\n");

    wcr_set(b, found_idx);
    wvr_set((uint32_t) addr & (~3U), found_idx);
    assert(wcr_is_enabled(found_idx));
    return 1;
}

int watchpt_delete(void *addr) {
    int found_idx = -1;
    for (int i=0; i<2; i++) {
        if (watches[i].addr == (uint32_t) addr) {
             found_idx = i;
             break;
        }
    }
    if (found_idx==-1) {
        trace("Deleting breakpoint that doesn't exist");
        return 0;
    }
    wcr_disable(found_idx);
    prefetch_flush();
    watches[found_idx].available = 1;
    return 1;
}

void watch_shutdown(void) {
    for (int i=0; i<2; i++) {
    	wcr_disable(i);
    }
}

void break_shutdown(void) {
    for (int i=0; i<6; i++) {
    	bcr_disable(i);
    }
}
