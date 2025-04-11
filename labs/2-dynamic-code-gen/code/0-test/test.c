// simple example of dynamically generating code: emit <ident>
// and <add_1> and call them.
#include "rpi.h"

//  from .list:
//  00008038 <ident>:
//      8038:   e12fff1e    bx  lr

void notmain() { 
    uint32_t code[2] = {0xe3a00003, 0xe12fff1e};
    uint32_t (*constant)(void) = (typeof(constant)) code;  
    trace("Got %d\n", constant());
}
