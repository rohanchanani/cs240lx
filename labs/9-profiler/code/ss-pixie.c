// a simple single step tracing example.
//
// lab: 
//   1. change this code so it is an instruction profiler 
//      (similar go gprof in 140e)
//   2. add PMU counters to make things more precise.
//      (you will have to change the <prefetch_abort_vector>
//      signature)
#include "rpi.h"
#include "ss-pixie.h"

#include "breakpoint.h"
#include "cpsr-util.h"
#include "memmap.h"
#include "asm-helpers.h"

cp_asm(scratch_2, p15, 0, c13, c0, 2)
cp_asm(scratch_3, p15, 0, c13, c0, 3)

static volatile uint32_t *counts;
static uint32_t code_size;
static int kmalloc_is_init = 0;
// counter of the number of instructions.
static volatile unsigned n_inst = 0;

// use a swi instruction to invoke system
//  see: <ss-pixie-asm.S>
int pixie_invoke_syscall(int syscall, ...);

// switch to SUPER mode and load <regs>
//  see: <ss-pixie-asm.S>
void pixie_switchto_super_asm(uint32_t regs[16]);

// switch to USER mode.
//  see: <ss-pixie-asm.S>
void pixie_switchto_user_asm(void);

// control output a bit: if non-zero print, otherwise don't.
#define pixout(args...) \
    do { if(pixie_verbose_p) output(args); } while(0)

static int pixie_verbose_p = 1;
void pixie_verbose(int verbose_p) {
    pixie_verbose_p = verbose_p;
}

// called on each single-step exception. see
// <ss-pixie-asm.S>
void prefetch_abort_vector(uint32_t pc) {
    trace("DIFF: %d\n", scratch_2_get() - scratch_3_get());
    if(!brkpt_fault_p())
        panic("have a non-breakpoint fault\n");

    n_inst++;
    uint32_t idx = (pc - ((uint32_t) __code_start__))/4;
    counts[idx]++;
    pixout("%d: ss fault: pc=%x\n", n_inst, pc);

    // set a mismatch on the fault pc so that we can run it.
    brkpt_mismatch_set(pc);

    // if you don't print: you don't have to do this.
    // if you do print, there is a race condition if we 
    // are stepping through the UART code --- note: we could
    // just check the pc and the address range of
    // uart.o
    while(!uart_can_put8())
        ;
}

// called before dying.  we make the symbol weak so
// that if the test case has, will override.
// this lets test cases do thier own internal
// checking.
void WEAK(pixie_die_handler)(uint32_t regs[16]) {
    output("done: dying!\n");
}

// very limited system calls.  we only need these
// b/c SS has to run at USER level so can't switch
// back.
void pixie_syscall(int sysno, uint32_t *regs) {
    // check the saved spsr and make sure is USER level.
    if(mode_get(spsr_get()) != USER_MODE)
        panic("not at USER level?\n");

    switch(sysno) {
    case PIXIE_SYS_DIE:
        pixie_die_handler(regs);
        clean_reboot();
    case PIXIE_SYS_STOP:
        pixout("done: pc=%x\n", regs[15]);
        // change to SUPER
        pixie_switchto_super_asm(regs);
        not_reached();
    default:
        panic("invalid syscall: %d\n", sysno);
    }
    not_reached();
}

// defines <cp_asm_set> macro.
#include "asm-helpers.h"

// 3-121 --- set exception jump table location.
cp_asm_set(vector_base_asm, p15, 0, c12, c0, 0)


// start single step mismatching.
//  1. sets up exception vectors (idempotent).
//  2. enables single stepping (idempotent)
//  3. switches to USER mode.
//
// NOTE:
//   if you want to ignore instructions until 
//   return back outside of <pixie_start>
//   1. get the return address before switching
//      to USER mode
//         ignore_until_pc = __builtin_return_address(0);
//   2. in the single-step handler: ignore all PC values 
//      until <pc> equals <ignore_until_pc>
void pixie_start(void) {
    // vector of exception handlers: see <ss-pixie-asm.S>
    // check alignment and then set the vector base to it.
    //
    if (!kmalloc_is_init) {
	kmalloc_is_init = 1;
    	kmalloc_init(1);
    }
    code_size = (uint32_t) __code_end__ - (uint32_t) __code_start__;
    counts = kmalloc(code_size);
    for (uint32_t i=0; i*4 < code_size; i++) {
        counts[i] = 0;
    }

    extern uint32_t pixie_exception_vec[];
    uint32_t vec = (uint32_t)pixie_exception_vec;
    unsigned rem = vec % 32;
    if(rem != 0)
        panic("interrupt vec not aligned to 32 bytes!\n", rem);
    vector_base_asm_set(vec);


    // enable mismatching.  note: we are currently
    // at privileged mode so won't start til we 
    // switch to to user mode.
    //
    // this routine is from 140e.  will: 
    //  1. enable the debug co-processor cp14 
    //  2. set a mismatch on address <0>.  once we are 
    //    at user-level, this will cause any pc != 0 (all 
    //    of them) to immediately mismatch
    brkpt_mismatch_start();

    // switch from SUPER to USER mode: not just a matter of
    // switching the cpsr since the sp,lr are different.

    // 1. sanity check that we are at SUPER_MODE
    if(mode_get(cpsr_get()) != SUPER_MODE)
        panic("not at SUPER level?\n");

    // 2. switch to USER.  will immediately
    // immediately start mismatching when
    // the mode switch occurs in routine. 
    pixie_switchto_user_asm();

    // 3. sanity check that at USER. 
    //
    // NOTE: this check adds extra instructions to the 
    // trace if you don't filter them (see note above)
    if(mode_get(cpsr_get()) != USER_MODE)
        panic("not at user level?\n");
}

// turn off single step matching. 
//
// we need to do a system call b/c we are running 
// at user level and thus can't write to the debug 
// co-processor
//
// alernative: catch the undefined instruction and 
// do it.
unsigned pixie_stop(void) {
    pixie_invoke_syscall(PIXIE_SYS_STOP);
    pixout("pixie: stopped!\n");
    return n_inst;
}

void pixie_dump(unsigned N) {
    // nothing to do if zero or no data
    if (N == 0 || code_size == 0) return;

    // clamp N to at most code_size
    if (N > code_size) N = code_size;

    // allocate our index buffer
    uint32_t *results = kmalloc(N * sizeof *results);
    if (!results) {
        trace("pixie_dump: kmalloc(%u) failed\n", N);
        return;
    }

    // 1) seed with the first N indices
    for (unsigned i = 0; i < N; ++i) {
        results[i] = i;
    }

    // 2) sort results[0…N-1] by counts[...] ascending
    for (unsigned i = 0; i + 1 < N; ++i) {
        for (unsigned j = i + 1; j < N; ++j) {
            if (counts[results[j]] < counts[results[i]]) {
                uint32_t tmp = results[i];
                results[i] = results[j];
                results[j] = tmp;
            }
        }
    }

    // 3) scan the rest of the array, replacing the current minimum
    //    whenever we find a bigger count, then "bubble" it into place
    for (unsigned i = N; i*4 < code_size; ++i) {
        if (counts[i] <= counts[results[0]]) 
            continue;
        results[0] = i;
        // bubble up: move new entry up until order is restored
        unsigned k = 0;
        while (k + 1 < N && counts[results[k]] > counts[results[k+1]]) {
            uint32_t tmp = results[k];
            results[k]    = results[k+1];
            results[k+1]  = tmp;
            ++k;
        }
    }

    // 4) print them out in descending order (largest first)
    for (unsigned i = 0; i < N; ++i) {
        unsigned rank = N - i;  // 1 = largest, N = smallest of top‐N
        uint32_t idx   = results[i];
        trace("Rank %d: address=%x count=%d\n",
              rank,
              idx * sizeof *counts + (uint32_t) __code_start__,
              counts[idx]);
    }
}
