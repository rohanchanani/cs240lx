#ifndef __ARMV6_ENCODINGS_H__
#define __ARMV6_ENCODINGS_H__

enum {
    armv6_lr = 14,
    armv6_pc = 15,
    armv6_sp = 13,
    armv6_r0 = 0,

    op_mov = 0b1101,
    armv6_mvn = 0b1111,
    armv6_orr = 0b1100,
    op_mult = 0b0000,

    cond_always = 0b1110
};

// trivial wrapper for register values so type-checking works better.
typedef struct {
    uint8_t reg;
} reg_t;
static inline reg_t reg_mk(unsigned r) {
    if(r >= 16)
        panic("illegal reg %d\n", r);
    return (reg_t){ .reg = r };
}

// how do you add a negative? do a sub?
static inline uint32_t armv6_mov(reg_t rd, reg_t rn) {
    // could return an error.  could get rid of checks.
    //         I        opcode        | rd
    return cond_always << 28
        | op_mov << 21 
        | rd.reg << 12 
        | rn.reg
        ;
}

static inline uint32_t 
armv6_mov_imm8_rot4(reg_t rd, uint32_t imm8, unsigned rot4) {
    if(imm8>>8)
        panic("immediate %d does not fit in 8 bits!\n", imm8);
    if(rot4 % 2)
        panic("rotation %d must be divisible by 2!\n", rot4);
    rot4 /= 2;
    if(rot4>>4)
        panic("rotation %d does not fit in 4 bits!\n", rot4);

    uint32_t result = 0xe3a00000;
    result |= (rd.reg << 12);
    result |= (rot4 << 8);
    result |= imm8;
    return result;
}

static inline uint32_t
armv6_mvn_imm8_rot4(reg_t rd, uint32_t imm8, unsigned rot4) {
    if(imm8>>8)
        panic("immediate %d does not fit in 8 bits!\n", imm8);
    if(rot4 % 2)
        panic("rotation %d must be divisible by 2!\n", rot4);
    rot4 /= 2;
    if(rot4>>4)
        panic("rotation %d does not fit in 4 bits!\n", rot4);

    uint32_t result = 0xe3e00000;
    result |= (rd.reg << 12);
    result |= (rot4 << 8);
    result |= imm8;
    return result;
}

static inline uint32_t 
armv6_mov_imm8(reg_t rd, uint32_t imm8) {
    return armv6_mov_imm8_rot4(rd,imm8,0);
}

static inline uint32_t 
armv6_mvn_imm8(reg_t rd, uint32_t imm8) {
    return armv6_mvn_imm8_rot4(rd, imm8, 0);
}

static inline uint32_t 
armv6_bx(reg_t rd) {
    return 0xe12fff10 | rd.reg;
}

// use 8-bit immediate imm8, with a 4-bit rotation.
static inline uint32_t 
armv6_orr_imm8_rot4(reg_t rd, reg_t rn, unsigned imm8, unsigned rot4) {
    if(imm8>>8)
        panic("immediate %d does not fit in 8 bits!\n", imm8);
    if(rot4 % 2)
        panic("rotation %d must be divisible by 2!\n", rot4);
    rot4 /= 2;
    if(rot4>>4)
        panic("rotation %d does not fit in 4 bits!\n", rot4);

    uint32_t result = 0xe3800000;
    result |= (rn.reg << 16);
    result |= (rd.reg << 12);
    result |= (rot4 << 8);
    result |= imm8;
    return result;
}

static inline uint32_t 
armv6_orr_imm8(reg_t rd, reg_t rn, unsigned imm8) {
    if(imm8>>8)
        panic("immediate %d does not fit in 8 bits!\n", imm8);

    return armv6_orr_imm8_rot4(rd, rn, imm8, 0);
}

// a4-80
static inline uint32_t 
armv6_mult(reg_t rd, reg_t rm, reg_t rs) {
    uint32_t result = 0xe0000090;
    result |= (rd.reg << 16);
    result |= (rs.reg << 12);
    result |= rm.reg;
    return result;
}


// load a word from memory[offset]
// ldr rd, [rn,#offset]
static inline uint32_t 
armv6_ldr_off12(reg_t rd, reg_t rn, int offset) {
    // a5-20
    uint32_t result = 0xe5100000;
    if (offset < 0) {
    	offset = -1*offset;
    } else {
    	result |= (1<<23);
    }
    if (((unsigned) offset) >> 12) {
    	panic("Immediate %d does not fit in 12 bits\n", offset);
    }
    result |= (rn.reg << 16);
    result |= (rd.reg << 12);
    result |= (unsigned) offset;
    return result;
}

/**********************************************************************
 * synthetic instructions.
 * 
 * these can result in multiple instructions generated so we have to 
 * pass in a location to store them into.
 */

uint32_t ror(uint32_t value, unsigned int shift) {
    // Determine the bit-width of the type.
    const unsigned int bit_width = 8 * sizeof(value);  // Typically 32 bits for uint32_t
    // Normalize the shift amount so it is within [0, bit_width-1].
    shift %= bit_width;
    
    // The rotation is a combination of a right shift and a left shift,
    // where the left shift "wraps" the discarded bits.
    return (value >> shift) | (value << (bit_width - shift));
}

static inline uint32_t rol(uint32_t value, unsigned int shift) {
    // shift is assumed to be less than 32.
    return (value << shift) | (value >> (32 - shift));
}

uint32_t can_encode_mov(uint32_t imm32, uint32_t *imm8, uint32_t *rot4) {
    for (uint32_t shift=0; shift < 32; shift += 2) {
    	uint32_t pot_imm8 = rol(imm32, shift);
	if (pot_imm8 <= 0xff) {
	    *imm8 = pot_imm8;
	    *rot4 = shift;
	    return 1;
	}
    }
    return 0;
}

static inline uint32_t *
armv6_load_imm32(uint32_t *code, reg_t rd, uint32_t imm32) {
    uint32_t imm8;
    uint32_t rot4;
    if (can_encode_mov(imm32, &imm8, &rot4)) {
    	*code++ = armv6_mov_imm8_rot4(rd, imm8, rot4);
    } else if (can_encode_mov(~imm32, &imm8, &rot4)) {
    	*code++ = armv6_mvn_imm8_rot4(rd, imm8, rot4);
    } else {
	uint32_t success = 0;
    	/*uint32_t bottom16 = imm32 & 0xffff;
	uint32_t top16 = imm32 & 0xffff0000;
	uint32_t imm8;
	uint32_t rot4;
	if (can_encode_mov(bottom16, &imm8, &rot4)) {
            uint32_t inst1 = armv6_mov_imm8_rot4(rd, imm8, rot4);
	    if (can_encode_mov(top16, &imm8, &rot4)) {
		*code++ = inst1;
		*code++ = armv6_orr_imm8_rot4(rd, rd, imm8, rot4);
		success = 1;
            }
	} else if (can_encode_mov(~bottom16, &imm8, &rot4)) {
	    uint32_t inst1 = armv6_mvn_imm8_rot4(rd, imm8, rot4);
            if (can_encode_mov(top16, &imm8, &rot4)) {
                *code++ = inst1;
                *code++ = armv6_orr_imm8_rot4(rd, rd, imm8, rot4);
		success = 1;
            }
	}
	*/
	if (!success) { 
	    uint32_t first8 = imm32 & 0xff;
	    uint32_t second8 = imm32 & 0xff00;
	    uint32_t third8 = imm32 & 0xff0000;
	    uint32_t fourth8 = imm32 & 0xff000000;
	    *code++ = armv6_mov_imm8(rd, first8);
	    uint32_t imm8;
	    uint32_t rot4;
	    assert(can_encode_mov(second8, &imm8, &rot4));
	    *code++ = armv6_orr_imm8_rot4(rd, rd, imm8, rot4);
	    assert(can_encode_mov(third8, &imm8, &rot4));
            *code++ = armv6_orr_imm8_rot4(rd, rd, imm8, rot4);
	    assert(can_encode_mov(fourth8, &imm8, &rot4));
            *code++ = armv6_orr_imm8_rot4(rd, rd, imm8, rot4);
	}
    }
    return code;
}

// MLA (Multiply Accumulate) multiplies two signed or unsigned 32-bit
// values, and adds a third 32-bit value.
//
// a4-66: multiply accumulate.
//      rd = rm * rs + rn.
static inline uint32_t
armv6_mla(reg_t rd, reg_t rm, reg_t rs, reg_t rn) {    
    uint32_t result = 0xe0200090;
    result |= (rd.reg << 16);
    result |= (rn.reg << 12);
    result |= (rs.reg << 8);
    result |= rm.reg;
    return result;
}

#endif
