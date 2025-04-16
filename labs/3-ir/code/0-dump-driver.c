// do a raw dump of all the values for a given keypress. 
//
// this is useful for seeing how your remote behaves.
#include "rpi.h"

// simple-minded log of timed reads (value, usec)
enum { TR_MAX = 255 };
typedef struct timed_reads {
    unsigned n;
    struct timed_read { 
        uint32_t usec;
        uint32_t v;
    } r[TR_MAX];
} tr_t;

enum {
    LEFT = 0xf708ff00,
    RIGHT = 0xa55aff00,
    OK = 0xe31cff00,
    UP = 0xe718ff00,
    DOWN = 0xad52ff00,
    NUM1 = 0xba45ff00,
    NUM2 = 0xb946ff00,
    NUM3 = 0xb847ff00,
    NUM4 = 0xbb44ff00,
    NUM5 = 0xbf40ff00,
    NUM6 = 0xbc43ff00,
    NUM7 = 0xf807ff00,
    NUM8 = 0xea15ff00,
    NUM9 = 0xf609ff00,
    NUM0 = 0xe619ff00,
    POUND = 0xf20dff00,
    STAR = 0xe916ff00
};

static inline tr_t tr_mk(void) {
    return (tr_t){};
}
// return timed read element at <i>: null if none.
struct timed_read *tr_elem(tr_t *t, unsigned i) {
    if(i >= t->n)
        return 0;
    return &t->r[i];
}

// LIFO add entry to timed read log <l>
static void tr_push(tr_t *l, uint32_t v, uint32_t usec) {
    if(l->n >= TR_MAX)
        panic("too many entries!\n");
    let e = &l->r[l->n++];
    e->usec = usec;
    e->v = v;
}

// loop while(gpio_read(pin) == v) until either:
//   1. the pin changes (return the number of usec passed)
//   2. <timeout> is exceeded (return 0).
static uint32_t read_while_eq(int pin, int v, unsigned timeout) {
    unsigned start = timer_get_usec_raw();
    while(1) {
        // we add +1 to make sure always return != 0
        if(gpio_read(pin) != v)
            return timer_get_usec_raw() - start + 1;
        // if timeout, return 0.
        if((timer_get_usec_raw() - start) >= timeout)
            return 0;
    }
}

uint32_t get_key() {
    
    enum { 
        input = 21,         // input pin: "S" on IR
        timeout = 40000,    // timeout in usec
    };

    gpio_set_input(input);
    // IR goes to 0 when there is signal.
    // We use a pullup to make sure no signal = 1
    // for sure.
    gpio_set_pullup(input);     

    // if this fails, your hardware isn't hooked up right
    if (!gpio_read(input)) {
    	return 0;
    }

    uint32_t v, t, idx;

    tr_t l = tr_mk();

    // again: default is 1, so nothing is happening.
    while(gpio_read(input) == 1);
    v = 0;
    
    // read values until timeout
    for(idx = 0;  idx < 255; idx++) {
        // read until gpio_read(input) != v or timeout
        if(!(t = read_while_eq(input, v, timeout))) {
            tr_push(&l, v, timeout);
            break;
        }
        tr_push(&l, v, t);
        // flip so get the next value
        v = 1 - v;
    }
    // print them out, two at a time so it's easy to see 
    // whats going on.
    uint32_t result = 0;
    if (idx < 67) {
	return 0;
    }
    let elem = tr_elem(&l, 0);
    if (!elem) {
    	return 0;
    }
    //output("%d: v=%d: usec=%d ", 0, elem->v, elem->usec);
    if (!(elem->v == 0 && elem->usec < 10000 && elem->usec > 8000)) {
        return 0;
    }
    elem = tr_elem(&l, 1);
    if (!elem) {
    	return 0;
    }
    //output("%d: v=%d: usec=%d ", 1, elem->v, elem->usec);
    if (!(elem->v == 1 && elem->usec < 5000 && elem->usec > 4000)) {
        return 0;
    }



        	
    for(unsigned i = 0; i < 32; i++) {
        let e = tr_elem(&l, 2*(i+1));
        assert(e);	    
        //output("%d: v=%d: usec=%d ", i, e->v, e->usec);
        // in case we don't have enough readings.
        e = tr_elem(&l, 2*(i+1)+1);
        assert(e);
	uint32_t bit = e->usec > 1100;
        //output("v=%d, usec=%d", e->v, e->usec);
        //output("\n");
	result |= (bit << i);
    }
    return result;
}

void notmain(void) {

    char HISTORY[10000];
    uint32_t i = 0;
    while (1) {
    	uint32_t result = get_key();
	if (!result) {
	     continue;
	}
	uint32_t success = 1;
	switch (result) {
	    case NUM0:
		HISTORY[i] = '0';
		break;
	    case NUM1:
		HISTORY[i] = '1';
                break;
	    case NUM2:
		HISTORY[i] = '2';
                break;
	    case NUM3:
		HISTORY[i] = '3';
                break;
	    case NUM4:
		HISTORY[i] = '4';
                break;
	    case NUM5:
		HISTORY[i] = '5';
                break;
            case NUM6:
		HISTORY[i] = '6';
                break;
            case NUM7:
		HISTORY[i] = '7';
                break;
            case NUM8:
   		HISTORY[i] = '8';             
   		break;
            case NUM9:
		HISTORY[i] = '9';
		break;
	    case POUND:
		HISTORY[i] = '+';
		break;
	    case STAR:
		HISTORY[i] = '*';
	    	break;
	    case DOWN:
		HISTORY[i] = '-';
		break;
	    case LEFT:
		HISTORY[i] = '/';
		break;
	    default:
		success = 0;
	}
	if (!success) {
	    continue;
	}
	HISTORY[i+1] = '\0';
	i++;
	uint32_t val = 0;
        char operation = '+';
        uint32_t operand = 0;
	for (int j=0; j<i; j++) {
	    if (HISTORY[j] == '+' || HISTORY[j]=='*' || HISTORY[j]=='-' || HISTORY[j]=='/') {
	    	if (operation=='+') {
		   val += operand;
		} else if (operation == '-') {
		   val -= operand;
		} else if (operation == '/') {
		   val /= operand;
		} else {
		   val *= operand;
		}
		operand = 0;
		operation = HISTORY[j];
	    } else {
	    	operand = 10*operand + (HISTORY[j]-'0');
	    }     	    
	}
	if (HISTORY[i-1] == '+' || HISTORY[i-1]=='*' || HISTORY[i-1]=='-' || HISTORY[i-1]=='/') {
            output("%d%c...=%d\n", val,operation, val);
        } else {
	    uint32_t prev = val;
            if (operation=='+') {
                val += operand;
            } else if (operation == '-') {
               val -= operand;
            } else if (operation == '/') {
               val /= operand;
            } else {
               val *= operand;
            }
	    output("%d%c%d=%d\n", prev, operation, operand, val);
        }
    }
}
