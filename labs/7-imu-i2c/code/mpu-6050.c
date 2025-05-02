// engler: simplistic mpu6050 driver code.
//
// we smash all the code in here so its easy to find in the lab
// setting: when it works, seperate it out!
//
// three parts:
//  1. i2c helpers (you don't have to modify)
//  2. accel routines (you have to finish)
//  3. gyro routines (you have to finish)
//
// two algorithms: 
//   - implement the code from scratch (fun! let us know you're
//     doing)
//   - grep for TODO and fill in.
//
// KEY: document why you are doing what you are doing.
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
//  **** put page numbers for any device-specific things you do ***
// 
// also: a sentence or two will go a long way in a year when you want 
// to re-use the code.
#include "rpi.h"
#include "rpi-math.h"
#include "mpu-6050.h"

/**********************************************************************
 * 1. i2c helpers (see i2c.h)  for reading and write individual registers,
 * and for doing burst reads of N registers.
 *
 * recall: each register has a 1 byte name and a 1 byte value.  we
 * read or write them explicitly using i2c rather than using memory
 * loads and stores (as we do with broadcom memory mapped device 
 * interfaces).
 *
 * you don't have to modify this.
 */

// read a single device register <reg> from i2c device 
// <addr> and return the result.
uint8_t imu_rd(uint8_t addr, uint8_t reg) {
    i2c_write(addr, &reg, 1);
    uint8_t v;
    i2c_read(addr,  &v, 1);
    return v;
}

// set a single device register <reg> on device
// <addr> to value <v>
// 
// the operation is sent over i2c as two 8-bit values: 
// (byte 0 = <reg>, byte 1 = <v>)
void imu_wr(uint8_t addr, uint8_t reg, uint8_t v) {
    uint8_t data[2];
    data[0] = reg;
    data[1] = v;
    i2c_write(addr, data, 2);
}

// do a "burst read" of <n> registers into buffer <v>, where 
//  - <addr> = device addr
//  - <base_reg> = lowest reg in sequence
//  - <n> = total number of 8-bit registers to read.
int imu_rd_n(uint8_t addr, uint8_t base_reg, uint8_t *v, uint32_t n) {
    i2c_write(addr, (void*) &base_reg, 1);
    return i2c_read(addr, v, n);
}

/**********************************************************************
 * 2. simple accel setup and use
 */

// IMU + accel register map
enum {
    // p6, p14
    SELF_X = 0x0d,
    SELF_Y = 0x0e,
    SELF_Z = 0x0f,
    SELF_A = 0x10,
    ALL_CONFIG = 0x1a,
    accel_config_reg = 0x1c,
    accel_off = 3,

    USER_CTRL = 0x6a,   // p 39

    // p31,32
    ACCEL_XOUT_H = 0x3b,
    accel_xout_l = 0x3c,
    accel_yout_h = 0x3d,
    accel_yout_l = 0x3e,
    accel_zout_h = 0x3f,
    accel_zout_l = 0x40,

    // p 41
    PWR_MGMT_1 = 0x6b,
    // p 42
    PWR_MGMT_2 = 108,

    // p 29
    INT_STATUS = 0x3a,
    // p 28
    INT_ENABLE = 0x38,
};

// returns a scaled milligauss value given the
// scale that <g> can range over.
static int mg_scaled(int v, int g) {
    return (v * 1000 * g) / SHRT_MAX;
}

// takes in raw data and scales it.
imu_xyz_t accel_scale(accel_t *h, imu_xyz_t xyz) {
    int g = h->g;
    int x = mg_scaled(h->g, xyz.x);
    int y = mg_scaled(h->g, xyz.y);
    int z = mg_scaled(h->g, xyz.z);
    return xyz_mk(x,y,z);
}

// check interrupt status (INT_STATUS) to see 
// if data is ready.
// 
// extension: hook up gpio interrupts and 
// pull the reading into a circular buffer
// (similar to device lab).
int accel_has_data(const accel_t *h) {
    return imu_rd(h->addr, INT_STATUS) & 1;
}


// combines a 8-bit <lo> and 8-bit <hi> from the sensor into
// a single *signed* 16-bit value.  you want to make sure that
// if the 16-th bit is set, the returned value will be negative.
// i'd suggest playing w/ gdb or small C programs to see that what
// C does matches your intuition.
static short mg_raw(uint8_t lo, uint8_t hi) {
    return (short) ((hi << 8) | lo);
}

// sanity testing code.
static void test_mg(int expected, uint8_t l, uint8_t h, unsigned g) {
    int s_i = mg_scaled(mg_raw(h,l),g);

    output("expect = %d, got %d", expected, s_i);
    if(expected == s_i)
        output("success!\n");
    else
        output("failed!\n");

    assert(s_i == expected);
}
    
// set to accel 2g (p14), bandwidth 20hz (p15)
// https://stackoverflow.com/questions/60419390/mpu-6050-correctly-reading-data-from-the-fifo-register
accel_t mpu6050_accel_init(uint8_t addr, unsigned accel_g) {
    unsigned g = 0;
    switch(accel_g) {
    case accel_2g: g = 2; break;
    case accel_4g: g = 4; break;
    case accel_8g: g = 8; break;
    case accel_16g: g = 16; break;
    default: panic("invalid g=%b\n", g);
    }

    // first test that your scaling works.
    // this is device independent.
    test_mg(0, 0x00, 0x00, 2);
    test_mg(350, 0x16, 0x69, 2);
    test_mg(1000, 0x40, 0x09, 2);
    test_mg(-350, 0xe9, 0x97, 2);
    test_mg(-1000, 0xbf, 0xf7, 2);

    // initialized your accel to 2g (accel_confi_reg)
    uint8_t config = imu_rd(addr, accel_config_reg);
    config = bits_set(config, 3, 4, accel_g);
    imu_wr(addr, accel_config_reg, config);
    imu_wr(addr, ALL_CONFIG, 0);


    output("accel_config_reg=%b\n", imu_rd(addr, accel_config_reg));
    return (accel_t) { .addr = addr, .g = g, .hz = 260 };
}

// hard reset: recall --- for all external devices connected to 3v or 
// 5v, rebooting the pi has no effect on the external device.  so either
// we would have to disconnect/reconnect the power (manually or w/ some
// transistor) or we can use the device control to do a hard reset.  we
// do the later.
void mpu6050_reset(uint8_t addr) {
    // make sure device is up.
    delay_ms(100);

    // page 41: to reset device: set bit 7 = 1 in register
    // PWR_MGMT_1 (register 0x6b)
    uint8_t pwr_mgmt = imu_rd(addr, PWR_MGMT_1);
    pwr_mgmt = bit_set(pwr_mgmt, 7);
    imu_wr(addr, PWR_MGMT_1, pwr_mgmt); 

    // XXX: we should read different registers and see that they
    // went back to startup.
    
    // give time to shutdown, spin up.
    delay_ms(100);
    assert(!(imu_rd(addr, PWR_MGMT_1) & (1<<7)));
    assert(!(imu_rd(addr, USER_CTRL)));

    if(bit_is_on(imu_rd(addr, PWR_MGMT_1), 6))
        output("device booted up in sleep mode!\n");

    // clear sleep mode: (PWR_MGMT_1)
    // if you do *NOT* do this, then thpoe device we have does not work.
    // according to my reading of the data sheet, the value of 0x6b should
    // be 0 after reset.  so i don't get this.
    uint8_t sleep = imu_rd(addr, PWR_MGMT_1);
    imu_wr(addr, PWR_MGMT_1, bits_set(sleep, 6, 6, 0));

    if(bit_is_on(imu_rd(addr, PWR_MGMT_1), 6))
        output("device still in sleep mode!\n");

    delay_ms(100);

    // page 39: USER_CTRL (register 0x6a): reset:
    //   - the signal path 
    //   - i2c master mode 
    //   - fifo
    // not sure if redundant after device reset --- datasheet
    // unclear --- so we do to be sure.
    imu_wr(addr, USER_CTRL, 7);

    delay_ms(100);

    // NOTE: enable interrupts only on the IMU, not on your pi.
    // (INT_ENABLE) after you config (p27):
    // - latch to be held high until cleared;
    // - read to clear it.
    imu_wr(addr, INT_ENABLE, 1);
    assert(imu_rd(addr, INT_ENABLE) & 1);
    trace("RESET SUCCESSFULLY\n");
}

// block until there is data and then return it (raw)
//
// p26 interprets the data.
// if high bit is set, then result is negative.
//
// read them all at once for consistent
// readings using autoincrement.
imu_xyz_t accel_rd(const accel_t *h) {

    uint8_t addr = h->addr;
    uint8_t regs[6];

    // wait until data.
    while(!accel_has_data(h))
        ;

    // read in from the IMU using imu_rd_n.
    //
    // NOTE: from page 32: the "high" byte has a register 
    // value *smaller than* the "low" byte.
    //
    //      xout[15:8] = 0x3b
    //      xout[7:0]  = 0x3c
    //      yout[15:8] = 0x3d
    //      yout[7:0]  = 0x3e
    //      zout[15:8] = 0x3f
    //      zout[7:0]  = 0x40

    // return a raw xyz point.
    int x =  0;
    int y =  0;
    int z =  0;

    // NOTE:
    //  - if this doesn't work, read regs one at a time.
    //  - you'll have to comine the two 8-bit unsigned
    //    regs into a signed 16 bit number using <mg_raw>
    uint8_t outs[6];
    imu_rd_n(addr, ACCEL_XOUT_H, outs, 6);
    x = mg_raw(outs[1], outs[0]);
    y = mg_raw(outs[3], outs[2]);
    z = mg_raw(outs[5], outs[4]);
    
    return xyz_mk(x,y,z);
}

uint8_t combine_two_three(uint8_t addr, uint8_t two_reg, uint8_t three_reg) {
    return (imu_rd(addr, two_reg) & 0b11100000 >> 3) | (0b11 & (imu_rd(addr, SELF_A) >> three_reg));
}

int accel_old_test(uint8_t addr) {
    accel_t h = mpu6050_accel_init(addr, accel_8g);
    mpu6050_reset(h.addr);
    uint8_t accel_config = imu_rd(h.addr, accel_config_reg);
    accel_config = bits_set(accel_config, 5, 7, 0);
    imu_wr(h.addr, accel_config_reg, accel_config);
    imu_xyz_t first_readings = accel_rd(&h);
    accel_config = imu_rd(h.addr, accel_config_reg);
    accel_config = bits_set(accel_config, 5, 7, 7);
    imu_wr(h.addr, accel_config_reg, accel_config);
    delay_us(250000);
    imu_xyz_t second_readings = accel_rd(&h);
    float x_str = second_readings.x - first_readings.x;
    float y_str = second_readings.y - first_readings.y;
    float z_str = second_readings.z - first_readings.z;

    uint8_t xa_upper = (imu_rd(h.addr, SELF_X) & 0b11100000) >> 3;
    uint8_t ya_upper = (imu_rd(h.addr, SELF_Y) & 0b11100000) >> 3;
    uint8_t za_upper = (imu_rd(h.addr, SELF_Z) & 0b11100000) >> 3;

    uint8_t xa_lower = (imu_rd(h.addr, SELF_A) & 0b110000) >> 4;
    uint8_t ya_lower = (imu_rd(h.addr, SELF_A) & 0b1100) >> 2;
    uint8_t za_lower = (imu_rd(h.addr, SELF_A) & 0b11);

    uint8_t xa_test = xa_upper | xa_lower;
    uint8_t ya_test = ya_upper | ya_lower;
    uint8_t za_test = za_upper | za_lower;

     float ft_x = xa_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (xa_test - 1.0f)/(32.0f - 2.0f));
    float ft_y = ya_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (ya_test - 1.0f)/(32.0f - 2.0f));
    float ft_z = za_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (za_test - 1.0f)/(32.0f - 2.0f));
    float x_diff = fabsf((x_str-ft_x)/ft_x);
    float y_diff = fabsf((y_str-ft_y)/ft_y);
    float z_diff = fabsf((z_str-ft_z)/ft_z);
    trace("X: %f, Y: %f, Z: %f\n", x_diff, y_diff, z_diff);
    return x_diff <= 0.14 && y_diff <= 0.14 && z_diff <= 0.14;
}

int accel_test(uint8_t dev_addr) {
    accel_t h = mpu6050_accel_init(dev_addr, accel_8g);
    mpu6050_reset(h.addr);
    uint8_t accel_config = imu_rd(h.addr, accel_config_reg);
    accel_config = bits_set(accel_config, 5, 7, 0);
    imu_wr(h.addr, accel_config_reg, accel_config);
    imu_xyz_t normal_readings = {0};
    for(int i = 0; i < 20; i++) {  // Discard first 20 readings
        normal_readings = accel_rd(&h);
        delay_ms(10);
    }

    imu_wr(h.addr, accel_config_reg, (accel_8g << 3) | 0b11100000);
    delay_ms(250);

    imu_xyz_t self_test_readings = {0};
    for(int i = 0; i < 20; i++) {  // Discard first 20 readings
        self_test_readings = accel_rd(&h);
        delay_ms(10);
    }

    // Calculate STR (Self-Test Response) = self_test_readings - normal_readings
    imu_xyz_t str = {
        .x = self_test_readings.x - normal_readings.x,
        .y = self_test_readings.y - normal_readings.y,
        .z = self_test_readings.z - normal_readings.z
    };


    uint8_t xa_upper = (imu_rd(dev_addr, SELF_X) & 0b11100000) >> 3;
    uint8_t ya_upper = (imu_rd(dev_addr, SELF_Y) & 0b11100000) >> 3;
    uint8_t za_upper = (imu_rd(dev_addr, SELF_Z) & 0b11100000) >> 3;

    uint8_t xa_lower = (imu_rd(dev_addr, 16) & 0b110000) >> 4;
    uint8_t ya_lower = (imu_rd(dev_addr, 16) & 0b1100) >> 2;
    uint8_t za_lower = (imu_rd(dev_addr, 16) & 0b11);

    uint8_t xa_test = xa_upper | xa_lower;
    uint8_t ya_test = ya_upper | ya_lower;
    uint8_t za_test = za_upper | za_lower;

    float ft_x = xa_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (xa_test - 1.0f)/(32.0f - 2.0f));
    float ft_y = ya_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (ya_test - 1.0f)/(32.0f - 2.0f));
    float ft_z = za_test == 0 ? 0 : 4096.0f * 0.34f * powf(0.92f/0.34f, (za_test - 1.0f)/(32.0f - 2.0f));
    float x_diff = fabsf((str.x - ft_x) / ft_x) * 100.0f;
    float y_diff = fabsf((str.y - ft_y) / ft_y) * 100.0f;
    float z_diff = fabsf((str.z - ft_z) / ft_z) * 100.0f;

    printk("Xa,ya,za test: %d, %d, %d\n", xa_test, ya_test, za_test);

    printk("Accel self-test results:\n");
    printk("X: STR=%d, FT=%f, diff=%f\n", str.x, ft_x, x_diff);
    printk("Y: STR=%d, FT=%f, diff=%f\n", str.y, ft_y, y_diff);
    printk("Z: STR=%d, FT=%f, diff=%f\n", str.z, ft_z, z_diff);

    int pass = (x_diff <= 14.0f) && (y_diff <= 14.0f) && (z_diff <= 14.0f);
    printk("Accel self-test %s\n", pass ? "PASSED" : "FAILED");

    imu_wr(dev_addr, accel_config_reg, accel_8g << 3);
    delay_ms(100);

    return pass;
}

/*********************************************************************
 * gyro code
 * 
 * don't trust the scaling  code.
 */

// gyro registers.
enum {
    // p13, p6
    CONFIG = 26, 
    // p14, p6
    GYRO_CONFIG = 27, 

    // p7
    GYRO_XOUT_H = 67,
};

static inline int 
mdps_scaled(int x, int dps_scale) {
    return (x * dps_scale) / 1000;
}

// not sure this is right: use the code below?
imu_xyz_t gyro_scale(gyro_t *h, imu_xyz_t xyz) {
    int dps = h->dps;
    int x = mdps_scaled(dps, xyz.x);
    int y = mdps_scaled(dps, xyz.y);
    int z = mdps_scaled(dps, xyz.z);
    return xyz_mk(x,y,z);
}

// not sure this is right.
static int dps_to_scale(unsigned dps) {
    switch(dps) {
    // we do this just for testing.
    case 245:
    case 250:  return  8750;
    case 500:  return 17500;
    case 1000: return 35000;
    case 2000: return 70000;
    default: panic("invalid dps: %d\n", dps);
    }
}

// not sure this is right.
static int mdps_scale_deg2(int deg, int dps) {
    // hack to get around no div
    if(dps == 250)
        return (deg * 250) / SHRT_MAX;
    else if(dps == 500)
        return (deg * 500) / SHRT_MAX;
    else
        panic("bad dps=%d\n", dps);
}

// not sure this is right.
static int mdps_scale_deg(int deg, int dps) {
    return (deg * dps_to_scale(dps)) /1000;
}

static inline int within(int exp, int have, int tol) {
    int diff = exp - have;
    if(diff < 0)
        diff = -diff;
    return diff <= tol;
}

static void test_dps(int expected_i, uint8_t h, uint8_t l, int dps) {
    int s_i = mdps_scale_deg(mg_raw(l, h), dps);
    expected_i *= 1000;
    int tol = 5;
    if(!within(expected_i, s_i, tol))
        panic("expected %d, got = %d, scale=%d\n", expected_i, s_i, dps);
    else
        output("expected %d, got = %d, (within +/-%d) scale=%d\n", expected_i, s_i, tol, dps);
}

gyro_t mpu6050_gyro_init(uint8_t addr, unsigned gyro_dps) { 
    // device independent testing.
    unsigned dps = 245;
    test_dps(0, 0x00, 0x00, dps);
    test_dps(100, 0x2c, 0xa4, dps);
    test_dps(200, 0x59, 0x49, dps);
    test_dps(-100, 0xd3, 0x5c, dps);

    dps = 0;
    switch(gyro_dps) {
    case gyro_250dps:   dps = 250; break;
    case gyro_500dps:   dps = 500; break;
    case gyro_1000dps:  dps = 1000; break;
    case gyro_2000dps:  dps = 2000; break;
    default: panic("invalid dps: %b\n", dps);
    }

    // you'll need to set CONFIG (p13) and GYRO_CONFIG (p14)
    imu_wr(addr, CONFIG, 0);
    imu_wr(addr, GYRO_CONFIG, (gyro_dps << 3));
    return (gyro_t) { .addr = addr, .dps = dps, .hz = 256 };
}

// use int or fifo to tell when data.
int gyro_has_data(const gyro_t *h) {
    return imu_rd(h->addr, INT_STATUS) & 1;
}

// return a single raw gyro reading.
imu_xyz_t gyro_rd(const gyro_t *h) {
    // not sure if we have to drain the queue if there are more readings?

    unsigned dps_scale = h->dps;
    uint8_t addr = h->addr;

    while(!gyro_has_data(h))
        ;

    int x=0,y=0,z=0;

    // you'll need to combine the 8-bit regs into a 16-bit using <mg_raw>
    uint8_t outs[6];
    imu_rd_n(addr, GYRO_XOUT_H, outs, 6);
    x = mg_raw(outs[1], outs[0]);
    y = mg_raw(outs[3], outs[2]);
    z = mg_raw(outs[5], outs[4]);

    return xyz_mk(x,y,z);
}


int gyro_test(uint8_t addr) {
    gyro_t g = mpu6050_gyro_init(addr, gyro_250dps);
    mpu6050_reset(g.addr);
    uint8_t gyro_config = imu_rd(g.addr, GYRO_CONFIG);
    gyro_config = bits_set(gyro_config, 5, 7, 0);
    imu_wr(g.addr, GYRO_CONFIG, gyro_config);
    imu_xyz_t first_readings = gyro_rd(&g);
    gyro_config = imu_rd(g.addr, GYRO_CONFIG);
    gyro_config = bits_set(gyro_config, 5, 7, 7);
    imu_wr(g.addr, GYRO_CONFIG, gyro_config);
    delay_us(250000);
    imu_xyz_t second_readings = gyro_rd(&g);
    float x_str = second_readings.x - first_readings.x;
    float y_str = second_readings.y - first_readings.y;
    float z_str = second_readings.z - first_readings.z;
    float ft_z =  25. * 131. * powf(1.046, (imu_rd(g.addr, SELF_Z) & 0x1f) - 1.);
    float ft_x =  25. * 131. * powf(1.046, (imu_rd(g.addr, SELF_X) & 0x1f) - 1.);
    float ft_y = -25. * 131. * powf(1.046, (imu_rd(g.addr, SELF_Y) & 0x1f) - 1.);
    float x_diff = fabsf((x_str-ft_x)/ft_x);
    float y_diff = fabsf((y_str-ft_y)/ft_y);
    float z_diff = fabsf((z_str-ft_z)/ft_z);
    trace("X: %f, Y: %f, Z: %f\n", x_diff, y_diff, z_diff);
    return x_diff <= 0.14 && y_diff <= 0.14 && z_diff <= 0.14;
}
