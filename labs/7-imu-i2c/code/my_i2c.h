#include "rpi.h"

void i2c_init(void);
void i2c_write(uint8_t addr, uint8_t *buf, unsigned n);
int i2c_read(uint8_t addr, uint8_t *buf, unsigned n);
