#include "rpi.h"
#include "memtrace.h"

#include "watchpoint.h"

#include "mmu.h"
// 140e exception handling support
#include "full-except.h"
// 140e helpers for getting exception reason.
#include "armv6-except.h"
// 140e code for full context switching
// (caller,callee and cpsr).
#include "switchto.h"

#include "sbrk-trap.h"

// 1 = we expect a domain fault.
// 0 = we expect a or a watchpoint fault.
// used to catch some mistakes.
static int expect_domain_fault_p = 1;

// right now we only allow a single checker.  wrap this
// up for multiple checkers.
static memtrace_fn_t pre;
static memtrace_fn_t post;
static void *data;

enum { 
    DOM_no_access   = 0b00, // any access = fault.
    // client accesses check against permission bits in tlb
    DOM_client      = 0b01,
    // don't use.
    // DOM_reserved    = 0b10,
    // TLB access bits are ignored.
    DOM_manager     = 0b11,
    // pick some unused domain id.
    kern_dom = 1,
    heap_dom = 2,
};

static int quiet_p = 0;
void memtrace_yap_off(void) { quiet_p = 1; }
void memtrace_yap_on(void)  { quiet_p = 0; }

// pre-computed domain register values.
static uint32_t trap_access = 0;
static uint32_t no_trap_access = 0;

static int trap_is_on_p(void) {
    return (domain_access_ctrl_get() == trap_access);
}
static void trap_on(void) {
    domain_access_ctrl_set(trap_access);

    // sanity check.  remove for speed.
    uint32_t v = domain_access_ctrl_get();
    assert(v = trap_access);
}

// turn heap-trapping off.
static void trap_off(void) {
    domain_access_ctrl_set(no_trap_access);

    // sanity check.  remove for speed.
    uint32_t v = domain_access_ctrl_get();
    assert(v = no_trap_access);
}

// turn memtracing on: wrapper with extra error checking.
void memtrace_trap_enable(void) {
    // need at least one handler!
    assert(pre || post);
    // if not true, didn't init
    assert(trap_access && no_trap_access);
    assert(!trap_is_on_p());
    trap_on();
}

// turn memtracing off: wrapper with extra error checking.
void memtrace_trap_disable(void) {
    // if not true, didn't init
    assert(trap_access && no_trap_access);
    assert(trap_is_on_p());
    trap_off();
}

// XXX: a good extension: change this so you look at the
// actual instruction and get the actual bytes.
static inline unsigned inst_nbytes(uint32_t inst) {
    return 4;
}

static void data_fault(regs_t *r) {
    // sanity check that we still at SUPER
    //   - should make it so we can run at user level.
    if(mode_get(r->regs[16]) != SUPER_MODE)
        panic("got a fault not at SUPER level?\n");

    // after a domain fault: call <pre>.  
    // after a watchpoint fault: call <post>.
    if (watchpt_fault_p()) {
        watchpt_off(watchpt_fault_addr());
        fault_ctx_t c = fault_ctx_mk(r, watchpt_fault_addr(), inst_nbytes(r->regs[15]), watchpt_load_fault_p());
        if (post)
            post(data, &c);
        trap_on();
        switchto(r);
        panic("SHOULDN'T REACH HERE\n");	
    }
    // b4-43 [140e pinned mem]
    uint32_t reason     = data_abort_reason();
    // b4-44 [140e pinned mem]
    uint32_t fault_addr = data_abort_addr();

    // b4-20 has the different reasons.
    if(reason != DOMAIN_SECTION_FAULT)
        panic("was not a debug fault: %b\n", reason);

    // Q: if we don't turn the trapping off?
    trap_off();

    // emulate the instruction.
    fault_ctx_t c = fault_ctx_mk(r, fault_addr, inst_nbytes(r->regs[15]), data_fault_from_ld());
    if (pre)
        pre(data, &c);
    // we expect exactly two legal fault 
    // locations: PUT32 and GET32.  Both have
    // trivial mem operations that we emulate.
    //  - PUT32 = str r1, [r0]
    //  - GET32 = ldr r0, [r0]
    watchpt_on(fault_addr);

    // drain printk to avoid the "can tx" race in UART.
    while(!uart_can_put8())
        ;

    switchto(r);
}

// initialize memtrace system.
void memtrace_init(
    void *data_h,
    memtrace_fn_t pre_h,
    memtrace_fn_t post_h,
    unsigned trap_dom) {

    // setting up VM does not belong here, but we do it to keep things
    // simple for today's lab.
    assert(!mmu_is_enabled());
    sbrk_init();
    assert(mmu_is_enabled());

    pre = pre_h;
    post = post_h;
    if(!pre && !post)
        panic("must supply one handler: pre=%x, post=%x\n", pre,post);
    data = data_h;
    assert(trap_dom < 16);

    trap_access = DOM_client << (kern_dom*2);

    no_trap_access = trap_access | DOM_client << (trap_dom*2);

    // XXX: what's the right way to handle SS exceptions at the same time?
    full_except_install(0);
    full_except_set_data_abort(data_fault);
}
