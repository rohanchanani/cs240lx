#include "stepper-int.h"
#include "timer-interrupt.h"
#include "cycle-count.h"
#include "rpi-inline-asm.h"
#include "math-helpers.h"

// you can/should play around with this
#define STEPPER_INT_TIMER_INT_PERIOD 500

static int first_init = 1;

#define MAX_STEPPERS 16
static stepper_int_t * my_steppers[MAX_STEPPERS];
static unsigned num_steppers = 0;
unsigned int_count = 0;

void stepper_int_handler(unsigned pc) {
    // check and clear timer interrupt
    dev_barrier();
    unsigned pending = GET32(IRQ_basic_pending);
    if((pending & RPI_BASIC_ARM_TIMER_IRQ) == 0)
        return;
    PUT32(ARM_Timer_IRQ_Clear, 1);
    dev_barrier();  

    for (int i=0; i<num_steppers; i++) {
        Q_t *my_queue = &my_steppers[i]->positions_Q;
        if (!Q_empty(my_queue)) {
            stepper_position_t *curr_pos = Q_start(my_queue);
            if (curr_pos->status == NOT_STARTED) {
                curr_pos->status = STARTED;
                my_steppers[i]->status = IN_JOB;
            } else if (curr_pos->status == STARTED) {
                int diff = curr_pos->goal_steps -  stepper_get_position_in_steps(my_steppers[i]->stepper);
                my_steppers[i]->status = IN_JOB;
                if (diff==0) {
                    Q_pop(my_queue);
                    curr_pos->status = FINISHED;
                    if (Q_empty(my_queue)) {
                        my_steppers[i]->status = NOT_IN_JOB;
                    }
                } else {
                    if (mod(int_count, divide(curr_pos->usec_between_steps, STEPPER_INT_TIMER_INT_PERIOD))==0) {
                        if (diff < 0) {
                            stepper_step_backward(my_steppers[i]->stepper);
                        } else {
                            stepper_step_forward(my_steppers[i]->stepper);
                        }
                    } 
                }
            } else {
                panic("STATUS IN A BAD STATE\n");
            }
        }
    }
    int_count++;
}

void interrupt_vector(unsigned pc){
    stepper_int_handler(pc);
}

stepper_int_t * stepper_init_with_int(unsigned dir, unsigned step){
    if(num_steppers == MAX_STEPPERS){
        return NULL;
    }

    stepper_t *new_stepper = stepper_init(dir, step);

    stepper_int_t *stepper = kmalloc(sizeof *stepper);
    stepper->stepper = new_stepper;
    stepper->status = NOT_IN_JOB;
    my_steppers[num_steppers] = stepper;
    num_steppers++;


    //initialize interrupts; only do once, on the first init
    if(first_init){
        first_init = 0;
        interrupt_init();
        cycle_cnt_init();
        // prescale = 1.
        timer_init(1, STEPPER_INT_TIMER_INT_PERIOD);
        cpsr_int_enable();
    }

    return stepper;
}

stepper_int_t * stepper_int_init_with_microsteps(unsigned dir, unsigned step, unsigned MS1, unsigned MS2, unsigned MS3, stepper_microstep_mode_t microstep_mode){
    unimplemented();
}

/* retuns the enqueued position. perhaps return the queue of positions instead? */
stepper_position_t * stepper_int_enqueue_pos(stepper_int_t * stepper, int goal_steps, unsigned usec_between_steps){
    stepper->status = IN_JOB;
    stepper_position_t *new_pos = kmalloc(sizeof(*new_pos));
    new_pos->next = 0;
    new_pos->goal_steps = goal_steps;
    new_pos->usec_between_steps = usec_between_steps;
    if (Q_empty(&stepper->positions_Q)) {
        new_pos->usec_at_prev_step = timer_get_usec();
    } else {
        unsigned abs;
        if (stepper->positions_Q.tail->goal_steps < 0) {
            abs = (unsigned) (-1 * stepper->positions_Q.tail->goal_steps);
        } else {
            abs = (unsigned) stepper->positions_Q.tail->goal_steps;
        }
        new_pos->usec_at_prev_step = stepper->positions_Q.tail->usec_at_prev_step + abs * stepper->positions_Q.tail->usec_between_steps;
    }
    new_pos->status = NOT_STARTED;
    Q_append(&stepper->positions_Q, new_pos);

    return new_pos;
}

int stepper_int_get_position_in_steps(stepper_int_t * stepper){
    return stepper_get_position_in_steps(stepper->stepper);
}

int stepper_int_is_free(stepper_int_t * stepper){
    return stepper->status == NOT_IN_JOB;
}

int stepper_int_position_is_complete(stepper_position_t * pos){
    return pos->status == FINISHED;
}

