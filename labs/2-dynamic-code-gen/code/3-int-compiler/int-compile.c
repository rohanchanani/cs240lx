#include "rpi.h"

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
    func_t = (func_t) compile;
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

void notmain(void) {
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

    cycle_cnt_init();

    unsigned n = NELEM(intv);

    // try with and without cache: but if you modify the routines to do 
    // jump-threadig, must either:
    //  1. generate code when cache is off.
    //  2. invalidate cache before use.
    caches_enable();

    cnt = 0;
    TIME_CYC_PRINT10("cost of generic-int calling",  generic_call_int(intv,n));
    demand(cnt == n*10, "cnt=%d, expected=%d\n", cnt, n*10);

    // rewrite to generate specialized caller dynamically.
    cnt = 0;
    TIME_CYC_PRINT10("cost of specialized int calling", specialized_call_int() );
    demand(cnt == n*10, "cnt=%d, expected=%d\n", cnt, n*10);

    cnt = 0;
    TIME_CYC_PRINT10("cost of compile-int calling",  int_compile(intv,n));
    demand(cnt == n*10, "cnt=%d, expected=%d\n", cnt, n*10);

    clean_reboot();
}
