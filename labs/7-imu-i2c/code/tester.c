#include "rpi.h"
#include "gpio.h"

static void show_level(const char *msg)
{
    printk("%s  SDA=%d  SCL=%d\n",
           msg,
           gpio_read(2),   // GPIO 2 = SDA1
           gpio_read(3));  // GPIO 3 = SCL1
}

void notmain(void)
{
    // 0. Put both pins in simple INPUT mode.
    gpio_set_function(2, GPIO_FUNC_INPUT);
    gpio_set_function(3, GPIO_FUNC_INPUT);

    // ---- round 1: external pull-ups only -------------------------
    gpio_pud_off(2);
    gpio_pud_off(3);
    delay_ms(1);           // let the pads settle
    show_level("external-pullup");

    // ---- round 2: force internal pull-down -----------------------
    gpio_set_pulldown(2);
    gpio_set_pulldown(3);
    delay_ms(1);
    show_level("internal-pulldown");

    // ---- round 3: release again ---------------------------------
    gpio_pud_off(2);
    gpio_pud_off(3);
    delay_ms(1);
    show_level("released-again");

    printk("Done.\n");
    while (1) ;            // stop here
}

