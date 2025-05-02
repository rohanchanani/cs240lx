// extensions: 
//  1. tune the different delays
//  2. make sure you handle failures and return error codes or 
//     explicitly die

#include "rpi.h"
#include "sw-i2c.h"

// Hardware-specific support functions that MUST be customized:
#define I2CSPEED 100

// can swap the two interfaces
#define USE_PULLUP
#ifdef USE_PULLUP

// put all the code that assumes the use of pullups.

void I2C_delay(i2c_t *h)
{
  volatile int v = 5;
  int i;

  for (i = 0; i < I2CSPEED / 2; ++i) {
    v;
  }
}


// this worked for me if i used pullup
static void pin_setup(uint32_t scl, uint32_t sda) {
    gpio_set_input(scl);
    gpio_set_input(sda);
    gpio_set_pullup(scl);
    gpio_set_pullup(sda);
    
}
#else

// or put the code that assumes you explicitly set scl/sda

// this worked for me if i explicitly set values.
static void pin_setup(uint32_t scl, uint32_t sda) {
    gpio_set_output(scl);
    gpio_set_output(sda);
    gpio_write(scl,1);
    gpio_write(sda,1);
}

#endif

i2c_t sw_i2c_init(uint8_t addr, uint32_t scl, uint32_t sda) {
    assert(scl<32);
    assert(sda<32);
    pin_setup(scl,sda);

    return (i2c_t) { 
        .is_transmit_p = 1, 
        .SCL = scl, 
        .SDA = sda, 
        .addr = addr 
    };
}

bool read_SCL(i2c_t *h) { // Return current level of SCL line, 0 or 1 
    if (true) {//!h->SCL_is_input_p) {
    	h->SCL_is_input_p = 1;
	gpio_set_input(h->SCL);
    }
    return gpio_read(h->SCL);
}

bool read_SDA(i2c_t *h) { // Return current level of SCL line, 0 or 1
    if (true) {//!h->SDA_is_input_p) {
        h->SDA_is_input_p = 1;
        gpio_set_input(h->SDA);
    }
    return gpio_read(h->SDA);
}

void set_SCL(i2c_t *h) {// Do not drive SCL (set pin high-impedance)
    if (true) {//!h->SCL_is_input_p) {
        h->SCL_is_input_p = 1;
        gpio_set_input(h->SCL);
    }
}

void clear_SCL(i2c_t *h) {// Do not drive SCL (set pin high-impedance)
    if (true) {//h->SCL_is_input_p) {
        h->SCL_is_input_p = 0;
        gpio_set_output(h->SCL);
    }
    gpio_write(h->SCL, 0);
}

void set_SDA(i2c_t *h) {// Do not drive SCL (set pin high-impedance)
    if (true) {//!h->SDA_is_input_p) {
        h->SDA_is_input_p = 1;
        gpio_set_input(h->SDA);
    }
}

void clear_SDA(i2c_t *h) {// Do not drive SCL (set pin high-impedance)
    if (true) {//h->SDA_is_input_p) {
        h->SDA_is_input_p = 0;
        gpio_set_output(h->SDA);
    }
    gpio_write(h->SDA, 0);
}

void arbitration_lost(void) {
    panic("Arbitration Lost!\n");
}

// Hardware-specific support functions that MUST be customized:
#define I2CSPEED 100

bool started = false; // global data

void i2c_start_cond(i2c_t *h)
{
  if (started) {
    // if started, do a restart condition
    // set SDA to 1
    set_SDA(h);
    I2C_delay(h);
    set_SCL(h);
    while (read_SCL(h) == 0) { // Clock stretching
      // You should add timeout to this loop
    }

    // Repeated start setup time, minimum 4.7us
    I2C_delay(h);
  }

  if (read_SDA(h) == 0) {
	  trace("reading 0 in start condition\n");
      arbitration_lost();
  }

  // SCL is high, set SDA from 1 to 0.
  clear_SDA(h);
  I2C_delay(h);
  clear_SCL(h);
  started = true;
}

void i2c_stop_cond(i2c_t *h)
{
  // set SDA to 0
  clear_SDA(h);
  I2C_delay(h);

  set_SCL(h);
  // Clock stretching
  while (read_SCL(h) == 0) {
    // add timeout to this loop.
  }

  // Stop bit setup time, minimum 4us
  I2C_delay(h);

  // SCL is high, set SDA from 0 to 1
  set_SDA(h);
  I2C_delay(h);

  if (read_SDA(h) == 0) {
    trace("Reading 0\n");
    arbitration_lost();
  }

  started = false;
}

// Write a bit to I2C bus
void i2c_write_bit(i2c_t *h, bool bit)
{
  if (bit) {
    set_SDA(h);
  } else {
    clear_SDA(h);
  }

  // SDA change propagation delay
  I2C_delay(h);

  // Set SCL high to indicate a new valid SDA value is available
  set_SCL(h);

  // Wait for SDA value to be read by target, minimum of 4us for standard mode
  I2C_delay(h);

  while (read_SCL(h) == 0) { // Clock stretching
    // You should add timeout to this loop
  }

  // SCL is high, now data is valid
  // If SDA is high, check that nobody else is driving SDA
  if (bit && (read_SDA(h) == 0)) {
    trace("writing and reading 0\n");
    arbitration_lost();
  }

  // Clear the SCL to low in preparation for next change
  clear_SCL(h);
}

// Read a bit from I2C bus
bool i2c_read_bit(i2c_t *h)
{
  bool bit;

  // Let the target drive data
  set_SDA(h);

  // Wait for SDA value to be written by target, minimum of 4us for standard mode
  I2C_delay(h);

  // Set SCL high to indicate a new valid SDA value is available
  set_SCL(h);

  while (read_SCL(h) == 0) { // Clock stretching
    // You should add timeout to this loop
  }

  // Wait for SDA value to be written by target, minimum of 4us for standard mode
  I2C_delay(h);

  // SCL is high, read out bit
  bit = read_SDA(h);

  // Set SCL low in preparation for next operation
  clear_SCL(h);

  return bit;
}

// Write a byte to I2C bus. Return 0 if ack by the target.
bool i2c_write_byte(bool send_start,
                    bool send_stop,
                    unsigned char byte, i2c_t *h)
{
  unsigned bit;
  bool     nack;

  if (send_start) {
    i2c_start_cond(h);
  }

  for (bit = 0; bit < 8; ++bit) {
    i2c_write_bit(h, (byte & 0x80) != 0);
    byte <<= 1;
  }

  nack = i2c_read_bit(h);

  if (send_stop) {
    i2c_stop_cond(h);
  }

  return nack;
}

uint8_t i2c_read_byte(i2c_t *h, bool done_p) {
    uint8_t byte = 0;

    // msb reads
    for (unsigned bit = 0; bit < 8; ++bit)
        byte = (byte << 1) | i2c_read_bit(h);

    // if it's the last byte, <done_p>=1
    i2c_write_bit(h, done_p);
    return byte;
}

int sw_i2c_write(i2c_t *h, uint8_t data[], unsigned nbytes) {
    uint32_t i;
    i2c_start_cond(h);
    if (i2c_write_byte(0, 0, h->addr << 1, h)) {
    	panic("failed to write byte\n");
    }
    for (i=0; i+1 < nbytes; i++) {
	if (i2c_write_byte(0, 0, data[i], h)) {
	    panic("failed to write byte\n");
	}
    }
    if (i2c_write_byte(0, 0, data[i], h)) {
    	panic("failed to write byte\n");
    }
    i2c_stop_cond(h);
    return 0;
}

int sw_i2c_read(i2c_t *h, uint8_t data[], unsigned nbytes) {
    i2c_start_cond(h);  // xfer start

    // send address for read: low bit is 1
    if(i2c_write_byte(0, 0, h->addr<<1|1, h))
        panic("nake: failed to write byte\n");

    // write a bit after each bit: are we done?
    for(unsigned i = 0; i < nbytes; i++)
        data[i] = i2c_read_byte(h, i==(nbytes-1));

    i2c_stop_cond(h);  // xfer end
    return 1;
}
