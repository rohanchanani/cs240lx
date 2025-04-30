#include "rpi.h"
#include "gpio.h"
#include "bit-support.h"

/*********************************************************************
 *  Minimal I²C driver (BSC0) – blocking / polling
 *********************************************************************/

enum {
    BSC0_BASE     = 0x20804000,
    BSC0_CTRL     = BSC0_BASE + 0x00,
    BSC0_STATUS   = BSC0_BASE + 0x04,
    BSC0_DLEN     = BSC0_BASE + 0x08,
    BSC0_ADDRESS  = BSC0_BASE + 0x0C,
    BSC0_FIFO     = BSC0_BASE + 0x10,
    BSC0_DIVIDER  = BSC0_BASE + 0x14,
    BSC0_DELAY    = BSC0_BASE + 0x18,
    BSC0_CLKT     = BSC0_BASE + 0x1c
};

static void dump_bsc(void)
{
    printk("C=%x  S=%x  DLEN=%u  A=%x  FIFO=%x\n",
           GET32(BSC0_CTRL),   GET32(BSC0_STATUS),
           GET32(BSC0_DLEN),   GET32(BSC0_ADDRESS),
           GET32(BSC0_FIFO));
}

/* call once, before you enable the BSC controller */
static void i2c_gpio_init(void)
{
    /* SDA0 = GPIO0, SCL0 = GPIO1 → ALT-0 selects the BSC peripheral */
    gpio_set_function(2, GPIO_FUNC_ALT0);   // SDA0
    gpio_set_function(3, GPIO_FUNC_ALT0);   // SCL0

    /* the external 4 k7 pull-ups on the IMU board do the work,
       so turn the on-chip pulls OFF (or leave them as pull-ups
       if you really want a weak 65 kΩ helper).                   */
    gpio_pud_off(2);
    gpio_pud_off(3);
}


static inline void bsc_clear_fifo_and_status(void)
{
    PUT32(BSC0_CTRL, bit_set(0, 15) | bits_set(0, 4, 5, 2));

    /* write-1-to-clear DONE, ERR, CLKT */
    PUT32(BSC0_STATUS, bit_set(0, 1) | bit_set(0, 8) | bit_set(0, 9));
}

void i2c_init(void)
{
    i2c_gpio_init();                 // <-- NEW

    PUT32(BSC0_DIVIDER, 1500);       // 100 kHz for a 150 MHz core
    bsc_clear_fifo_and_status();
    // disable clock-stretch timeout while we bring the IMU up
    //PUT32(BSC0_DELAY , 0);   // optional: keep default sampling delays
    //PUT32(BSC0_CLKT  , 0);   // 0 = timeout disabled

}

/*********************************************************************
 *  Blocking BSC-write with explicit error tracing.
 *  Returns  0  on success
 *          -1  on “NOACK”  (ERR bit set – slave did not acknowledge)
 *          -2  on “TIMEOUT” (CLKT bit set – clock-stretch watchdog)
 *********************************************************************/
int i2c_write(uint8_t addr, const uint8_t *buf, unsigned n)
{
    if (n == 0) return 0;                     // nothing to send

    /* 0.  reset controller state */
    bsc_clear_fifo_and_status();

    PUT32(BSC0_ADDRESS, addr & 0x7F);
    PUT32(BSC0_DLEN   , n);

    /* 1. prime the TX FIFO (max 16 bytes) */
    unsigned i = 0;
    while (i < n && (GET32(BSC0_STATUS) & (1 << 4)))   /* TXD = 1 ? */
        PUT32(BSC0_FIFO, buf[i++]);

    /* 2. kick the transfer  (I2CEN | ST | READ=0) */
    PUT32(BSC0_CTRL, (1 << 15) | (1 << 7));

    /* 3. main wait loop */
    while (1) {
        uint32_t s = GET32(BSC0_STATUS);

        /* ---- error paths first --------------------------------- */
        if (s & (1 << 8)) {                    /* ERR  -> NOACK     */
            trace("NOACK during write\n");
            PUT32(BSC0_STATUS, (1 << 8) | (1 << 1));   // clear ERR + DONE
            return -1;
        }
        if (s & (1 << 9)) {                    /* CLKT -> TIMEOUT   */
            trace("TIMEOUT waiting for SCL\n");
            PUT32(BSC0_STATUS, (1 << 9) | (1 << 1));
            return -2;
        }

        /* ---- feed remaining bytes whenever FIFO has room ------- */
        if (i < n && (s & (1 << 4))) {         /* TXD = 1           */
            PUT32(BSC0_FIFO, buf[i++]);
            continue;
        }

        /* ---- normal exit: controller asserts DONE -------------- */
        if (s & (1 << 1)) {                    /* DONE = 1          */
            PUT32(BSC0_STATUS, (1 << 1));      /* clear it          */
            return 0;
        }
        /* otherwise TA is still 1 → engine busy; loop again */
    }
}


int i2c_read(uint8_t addr, uint8_t *buf, unsigned n)
{
    bsc_clear_fifo_and_status();

    PUT32(BSC0_ADDRESS, addr & 0x7F);
    PUT32(BSC0_DLEN   , n);

    /* start READ: ST=1, READ=1 */
    uint32_t c = GET32(BSC0_CTRL);
    c = bit_set(c, 15);
    c = bit_set(c, 7);          /* ST   */
    c = bit_set(c, 0);          /* READ */
    PUT32(BSC0_CTRL, c);

    unsigned i = 0;
    while (i < n) {
        /* wait until FIFO has a byte */
	uint32_t s;
        while (1) {
            s = GET32(BSC0_STATUS);
        
            if (s & bit_set(0,5))                 /* RXD → byte waiting */
                break;
        
            if (s & bit_set(0,8)) {               /* ERR → NACK */
		dump_bsc();
                PUT32(BSC0_STATUS, bit_set(0,8)); /* clear */
		trace("Slave noack\n");
		return -1;                        /* or retry */
            }
            if (s & bit_set(0,9)) {               /* CLKT → clock-stretch timeout */
                PUT32(BSC0_STATUS, bit_set(0,9));
		trace("Timeout\n");
                return -2;
            }
            if (s & bit_set(0,1)) {               /* DONE but no RXD */
                trace("Done but nothing\n");
		return 0;                         /* nothing transferred */
            }
        }
        buf[i++] = GET32(BSC0_FIFO) & 0xFF;
    }
    
    while (!(GET32(BSC0_STATUS) & bit_set(0,1)));      /* DONE */
    PUT32(BSC0_STATUS, bit_set(0,1));
    return i;
}

