#include <assert.h>
#include <sys/types.h>
#include <string.h>
#include "libunix.h"
#include <unistd.h>
#include "code-gen.h"
#include "armv6-insts.h"

static int jump(uint32_t dst) {
    return 0xe12fff10 | (dst << 0);
}
static int push(uint32_t dst) {
    return 0xe52d0004 | (dst << 12);
}
static int pop(uint32_t dst) {
    return 0xe49d0004 | (dst << 12);
}
static int load_3(uint32_t dst, uint32_t src1, uint32_t src2) {
    return 0xe7900000 | (dst << 12) | (src1 << 16) | (src2 << 0);
}
static int load_2(uint32_t dst, uint32_t src1) {
    return 0xe5900000 | (dst << 12) | (src1 << 16);
}
static int store_3(uint32_t dst, uint32_t src1, uint32_t src2) {
    return 0xe7800000 | (dst << 12) | (src1 << 16) | (src2 << 0);
}
static int store_2(uint32_t dst, uint32_t src1) {
    return 0xe5800000 | (dst << 12) | (src1 << 16);
}
static int move(uint32_t dst, uint32_t src1) {
    return 0xe1a00000 | (dst << 12) | (src1 << 0);
}

/*
 *  1. emits <insts> into a temporary file: (use create_file
 *     write_exact, and then close the fd (otherwise).
 *  2. compiles it: 
 *      - look in examples/make.sh or the normal pi compilation 
 *         commands to see what commands to run.
 *      - use <run_system> to run them.
 *  3. read the results back in using <read_file> and return the pointer
 */
uint32_t *insts_emit(unsigned *nbytes, char *insts) {
    // check libunix.h --- create_file, write_exact, run_system, read_file.
    int fd = create_file("tmp.s");
    assert(fd);
    write_exact(fd, insts, strlen(insts));
    run_system("arm-none-eabi-as tmp.s -o temp1 && arm-none-eabi-objcopy -O binary temp1 out.bin");
    return read_file(nbytes, "out.bin");


}

/*
 * a cross-checking hack that uses the native GNU compiler/assembler to 
 * check our instruction encodings.
 *  1. compiles <insts> using <insts_emit>
 *  2. compares <code,nbytes> to the result of (1) for equivalance.
 *  3. prints out a useful error message if it did not succeed!!
 */
void insts_check(char *insts, uint32_t *code, unsigned nbytes) {
    // make sure you print out something useful on mismatch!
    uint32_t acc_nbytes;
    uint32_t *acc_code = insts_emit(&acc_nbytes, insts);
    if (nbytes != acc_nbytes) {
    	panic("Compiled code and provided code have different lengths\n");
    }
    for (int i=0; i*4 < nbytes; i++) {
    	if (code[i] != acc_code[i]) {
	    panic("Instruction %d does not match: correct=%x, yours=%x\n", i, acc_code[i], code[i]); 
	}
    }
}

// check a single instruction.
void check_one_inst(char *insts, uint32_t inst) {
    return insts_check(insts, &inst, 4);
}

// helper function to make reverse engineering instructions a bit easier.
void insts_print(char *insts) {
    // emit <insts>
    unsigned gen_nbytes;
    uint32_t *gen = insts_emit(&gen_nbytes, insts);

    // print the result.
    output("getting encoding for: < %20s >\t= [", insts);
    unsigned n = gen_nbytes / 4;
    for(int i = 0; i < n; i++)
         output(" 0x%x ", gen[i]);
    output("]\n");
}



// helper function for reverse engineering.  you should refactor its interface
// so your code is better.
uint32_t emit_rrr(const char *op, char **regs, uint32_t n_regs) {
    char buf[1024];
    char buf1[10];
    char buf2[10];
    char buf3[10];
    if (strncmp(op, "ldr", 3)==0 || strncmp(op, "str", 3)==0) {
    	if (n_regs==2) {
	   sprintf(buf1, "[%s]", regs[1]);
           regs[1] = buf1;	   
	} else if (n_regs==3) {
	   sprintf(buf1, "[%s", regs[1]);
	   sprintf(buf2, "%s]", regs[2]);
	   regs[1] = buf1;
	   regs[2] = buf2;
	} else {
	   panic("Load with weird reg num\n");
	}
    } else if (strncmp(op, "push", 4)==0 || strncmp(op, "pop", 3) == 0) {
    	assert(n_regs == 1);
	sprintf(buf1, "{%s}", regs[0]);
	regs[0] = buf1;
    }
    sprintf(buf, "%s %s", op, regs[0]);
    for (int i=1; i<n_regs; i++) {
	char tmp[10];
	strcat(buf, ", ");
	strcat(buf, regs[i]);
    }

    uint32_t n;
    uint32_t *c = insts_emit(&n, buf);
    assert(n == 4);
    return *c;
}

// overly-specific.  some assumptions:
//  1. each register is encoded with its number (r0 = 0, r1 = 1)
//  2. related: all register fields are contiguous.
//
// NOTE: you should probably change this so you can emit all instructions 
// all at once, read in, and then solve all at once.
//
// For lab:
//  1. complete this code so that it solves for the other registers.
//  2. refactor so that you can reused the solving code vs cut and pasting it.
//  3. extend system_* so that it returns an error.
//  4. emit code to check that the derived encoding is correct.
//  5. emit if statements to checks for illegal registers (those not in <src1>,
//    <src2>, <dst>).
void derive_op_rrr(const char *name, const char *opcode, 
        const char **regs, uint32_t n_regs) {

    char *fix = "r0";

    unsigned op = ~0;

    unsigned reg_off[n_regs];
    char *input_regs[n_regs];
    for (uint32_t i = 0; i<n_regs; i++) {
    	reg_off[i] = 0;
        uint32_t always_0 = ~0, always_1 = ~0;

        // compute any bits that changed as we vary d.
        for(unsigned k = 0; regs[k]; k++) {
	    for (unsigned j = 0; j<n_regs; j++) {
                input_regs[j] = j==i ? (char *) regs[k] : (char *) fix;
            }
	    uint32_t u = emit_rrr(opcode, input_regs, n_regs);

            // if a bit is always 0 then it will be 1 in always_0
            // NOTE the unary complement.
            always_0 &= ~u;

            // if a bit is always 1 it will be 1 in always_1, otherwise 0
            always_1 &= u;
        }

        if(always_0 & always_1) 
            panic("impossible overlap: always_0 = %x, always_1 %x\n", 
                always_0, always_1);

        // bits that never changed
        uint32_t never_changed = always_0 | always_1;
        // bits that changed: these are the register bits.
        uint32_t changed = ~never_changed;

        output("register %d are bits set in: %x\n", i, changed);

        // find the offset.  we assume register bits are contig and within 0xf
        reg_off[i] = ffs(changed)-1;
        
        // check that bits are contig and at most 4 bits are set.
        //if(((changed >> reg_off[i]) & ~0xf) != 0)
        //    panic("weird instruction!  expecting at most 4 contig bits: %x\n", changed);
        // refine the opcode: note until you solve for the other registers
        // this includes s1 and s2 bits
        op &= never_changed;

    }

    output("opcode is in =%x\n", op);

    for (int i=0; i<n_regs; i++) {input_regs[i] = "r0"; }
    op &= emit_rrr(opcode, input_regs, n_regs);

    // emit: NOTE: obviously, currently <src1_off>, <src2_off> are not 
    // defined (so solve for them) and opcode needs to be refined more.
    output("static int %s(uint32_t dst", name);
    for (uint32_t i=1; i<n_regs; i++) {
    	output(", uint32_t src%d", i);
    }
    output(") {\n");
    output("    return 0x%x | (dst << %d)", op, reg_off[0]);
    for (uint32_t i=1; i<n_regs; i++) {
	   output(" | (src%d << %d)",i, reg_off[i]);
    }
    output(";\n}\n");
}

/*
 * 1. we start by using the compiler / assembler tool chain to get / check
 *    instruction encodings.  this is sleazy and low-rent.   however, it 
 *    lets us get quick and dirty results, removing a bunch of the mystery.
 *
 * 2. after doing so we encode things "the right way" by using the armv6
 *    manual (esp chapters a3,a4,a5).  this lets you see how things are 
 *    put together.  but it is tedious.
 *
 * 3. to side-step tedium we use a variant of (1) to reverse engineer 
 *    the result.
 *
 *    we are only doing a small number of instructions today to get checked off
 *    (you, of course, are more than welcome to do a very thorough set) and focus
 *    on getting each method running from beginning to end.
 *
 * 4. then extend to a more thorough set of instructions: branches, loading
 *    a 32-bit constant, function calls.
 *
 * 5. use (4) to make a simple object oriented interface setup.
 *    you'll need: 
 *      - loads of 32-bit immediates
 *      - able to push onto a stack.
 *      - able to do a non-linking function call.
 */
int main(void) {
    // part 1: we gave the code code to do this.
    output("-----------------------------------------\n");
    output("part1: checking: correctly generating assembly.\n");
    insts_print("add r0, r0, r1");
    insts_print("bx lr");
    insts_print("mov r0, #1");
    insts_print("nop");
    output("\n");
    output("success!\n");

    // part 2: implement <check_one_inst> so these checks pass.
    // these should all pass.
    output("\n-----------------------------------------\n");
    output("part 2: checking we correctly compare asm to machine code.\n");
    check_one_inst("add r0, r0, r1", 0xe0800001);
    check_one_inst("bx lr", 0xe12fff1e);
    check_one_inst("mov r0, #1", 0xe3a00001);
    check_one_inst("nop", 0xe1a00000);
    output("success!\n");

    // part 3: sanity check the add encoding instruction (see armv6-insts.h)
    output("\n-----------------------------------------\n");
    output("part3: checking that we can generate an <add> by hand\n");
    check_one_inst("add r0, r1, r2", arm_add(arm_r0, arm_r1, arm_r2));
    check_one_inst("add r3, r4, r5", arm_add(arm_r3, arm_r4, arm_r5));
    check_one_inst("add r6, r7, r8", arm_add(arm_r6, arm_r7, arm_r8));
    check_one_inst("add r9, r10, r11", arm_add(arm_r9, arm_r10, arm_r11));
    check_one_inst("add r12, r13, r14", arm_add(arm_r12, arm_r13, arm_r14));
    check_one_inst("add r15, r7, r3", arm_add(arm_r15, arm_r7, arm_r3));
    output("success!\n");

    // part 4: implement the code so it will derive the add instruction.
    output("\n-----------------------------------------\n");
    output("part4: checking that we can reverse engineer an <add>\n");

    const char *all_regs[] = {
                "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
                "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
                0 
    };
    const char *some_regs[] = {"r4", "r5", "r9", "r10", 0};

    // XXX: should probably pass a bitmask in instead.
    derive_op_rrr("arm_add", "add", all_regs,3);
    derive_op_rrr("jump", "bx", all_regs,1);
    derive_op_rrr("push", "push", some_regs,1);
    derive_op_rrr("pop", "pop", some_regs,1);
    derive_op_rrr("load_3", "ldr", some_regs,3);
    derive_op_rrr("load_2", "ldr", some_regs,2);
    derive_op_rrr("store_3", "str", some_regs,3);
    derive_op_rrr("store_2", "str", some_regs,2);
    derive_op_rrr("move", "mov", some_regs,2);

    check_one_inst("add r0, r1, r2", arm_add(arm_r0, arm_r1, arm_r2));
    check_one_inst("add r3, r4, r5", arm_add(arm_r3, arm_r4, arm_r5));
    check_one_inst("add r6, r7, r8", arm_add(arm_r6, arm_r7, arm_r8));
    check_one_inst("add r9, r10, r11", arm_add(arm_r9, arm_r10, arm_r11));
    check_one_inst("add r12, r13, r14", arm_add(arm_r12, arm_r13, arm_r14));
    check_one_inst("add r15, r7, r3", arm_add(arm_r15, arm_r7, arm_r3));

    check_one_inst("bx r0", jump(0));
    check_one_inst("bx r3", jump(3));
    check_one_inst("bx r5", jump(5));

    check_one_inst("push {r4}", push(4));
    check_one_inst("pop {r3}", pop(3));
    check_one_inst("ldr r2, [r3, r10]", load_3(2, 3, 10));
    check_one_inst("ldr r3, [r7]", load_2(3, 7));
    check_one_inst("str r2, [r3, r10]", store_3(2, 3, 10));
    check_one_inst("str r3, [r7]", store_2(3, 7));
    check_one_inst("mov r2, r9", move(2, 9));




    output("All TESTS PASSED!\n");

    // NOW:
    //   1. get the encodings for other instructions you used.
    //   2. write a routine that will check all the register
    //      permutations.
    //   3. write code to automatically emit the instruction encoder.
    return 0;
}
