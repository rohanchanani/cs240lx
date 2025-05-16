// simple PMU test: measure cycles, instructions and stalls
// using the raw interface.
#include "rpi.h"
#include "rpi-pmu.h"
#define NELEM(x) (sizeof(x) / sizeof((x)[0]))
#include "cycle-util.h"

typedef void (*int_fp)(void);

static volatile unsigned cnt = 0;

// fake little "interrupt" handlers: useful just for measurement.
void int_0() { cnt++; }
void int_1() { cnt++; }
void int_2() { cnt++; }
void int_3() { cnt++; }
void int_4() { cnt++; }
void int_5() { cnt++; }
void int_6() { cnt++; }
void int_7() { cnt++; }

void generic_call_int(int_fp *intv, unsigned n) { 
    for(unsigned i = 0; i < n; i++)
        intv[i]();
}

// you will generate this dynamically.
void specialized_call_int(void) {
    int_0();
    int_1();
    int_2();
    int_3();
    int_4();
    int_5();
    int_6();
    int_7();
}

uint32_t pc_val_get(void) {
    uint32_t pc;
    asm volatile ("mov %0, pc" : "=r" (pc));
    return pc;
}

static inline uint32_t armv6_push(int reg) {
    assert(reg<16);
    uint32_t result = 0xe92d0000;
    return result | (1 << reg);
}
static inline uint32_t armv6_pop(int reg) {
    assert(reg<16);
    uint32_t result = 0xe8bd0000;
    return result | (1 << reg);
}

static inline uint32_t armv6_bx(uint32_t reg) {
    assert(reg<16);
    uint32_t result = 0xe12fff10 | reg;
    return result;
}

static inline uint32_t armv6_bl(uint32_t bl_pc, uint32_t target) {
     int result = (int) (target - (bl_pc+8)) ;
     return 0xeb000000 | ((result >> 2) & 0xffffff);
}

static inline uint32_t armv6_b(uint32_t bl_pc, uint32_t target) {
     int result = (int) (target - (bl_pc+8)) ;
     return 0xea000000 | ((result >> 2) & 0xffffff);
}

typedef void (*func_t)(void);

func_t compile(int_fp *intv, unsigned n) {
    int inst = 0;
    static uint32_t compile[1000];
    compile[inst++] = armv6_push(14);
    for (int i = 0; i < n; i++) {
 	compile[inst] = armv6_bl((uint32_t) &compile[inst], (uint32_t) intv[i]);
       inst++;	
    }
    compile[inst++] = armv6_pop(14);
    compile[inst++] = armv6_bx(14);
    //result[inst++] = armv6_bx(pc_val_get(), (uint32_t) intv[n-1]);
    func_t fp = (func_t) compile;
    return fp;
}


void int_compile(int_fp *intv, unsigned n) {
     int inst = 0;
     static uint32_t compile[1000];
     compile[inst++] = armv6_push(14);
     for (int i = 0; i < n; i++) {
 	compile[inst] = armv6_bl((uint32_t) &compile[inst], (uint32_t) intv[i]);
        inst++;	
     }
     compile[inst++] = armv6_pop(14);
     compile[inst++] = armv6_bx(14);
     //result[inst++] = armv6_bx(pc_val_get(), (uint32_t) intv[n-1]);
     void (*fp)(void) = (typeof(fp)) compile;
     fp();
}

__attribute__((noinline)) 
void
measure_generic(const char *msg) {
    uint32_t cyc_s, cyc_e;
    uint32_t inst0_s, inst0_e;
    uint32_t stall1_s, stall1_e;

    int_fp intv[] = {
        int_0,
        int_1,
        int_2,
        int_3,
        int_4,
        int_5,
        int_6,
        int_7
    };

    unsigned n = NELEM(intv);

    pmu_stmt_measure(msg, 
            branch_miss, 
            inst_stall, 
    {
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
        generic_call_int(intv, n);
    });
}

__attribute__((noinline)) 
void
measure_specialized(const char *msg) {
    uint32_t cyc_s, cyc_e;
    uint32_t inst0_s, inst0_e;
    uint32_t stall1_s, stall1_e;

    int_fp intv[] = {
        int_0,
        int_1,
        int_2,
        int_3,
        int_4,
        int_5,
        int_6,
        int_7
    };
    unsigned n = NELEM(intv);

    pmu_stmt_measure(msg, 
            branch_miss, 
            inst_stall, 
    {
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
        specialized_call_int();
    });
}

__attribute__((noinline)) 
void
measure_compile(const char *msg) {

    int_fp intv[] = {
        int_0,
        int_1,
        int_2,
        int_3,
        int_4,
        int_5,
        int_6,
        int_7
    };
    unsigned n = NELEM(intv);


    pmu_stmt_measure(msg, 
            branch_miss, 
            inst_stall, 
    {
        func_t fp = compile(intv, n);
        fp();
        fp();
        fp();
        fp();
        fp();
        fp();
        fp();
        fp();
        fp();
        fp();
    });
}

void notmain(void) {
    output("---------------------------------------------------\n");
    measure_generic("generic");
    measure_specialized("specialized");
    measure_compile("compile");

    caches_enable();
    output("---------------------------------------------------\n");
    measure_generic("cache generic");
    measure_specialized("cache specialized");
    measure_compile("cache compile");
}
