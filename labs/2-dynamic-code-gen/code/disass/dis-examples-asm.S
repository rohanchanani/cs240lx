@ put any assembly you want to see machine code for
@ in here
#include "rpi-asm.h"

@ can disassemble the machine code to see what these are

mov r0, #0xc6
orr r0, r0, #0x2300
orr r0, r0, #0x7b0000
orr r0, r0, #0x32000000

