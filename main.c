/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zaurus SL-C3x00 application: OSSJ 2026 demo, LCD terminal with BLE beacons
 * and a clock.
 *
 * Shell on the LCD, typed on the machine's keyboard, with the i2c, gpio,
 * input and device commands built in. Output is copied to the UART. The
 * green LED blinks to show the system is alive. "input dump on" shows the
 * key and switch events.
 *
 * "beacon" switches the LCD to the distance to the Bluetooth LE beacons
 * around, seen through a USB Bluetooth dongle on the USB host port,
 * refreshed every second like top; q goes back to the shell (apps/beacon).
 * Bluetooth is started here before the LED starts blinking, as in the
 * usbh_ble_beacon sample.
 *
 * "clock" switches it to the LVGL clock of the lvgl_clock sample, and
 * "clock 13:45" sets the clock to 13:45 first; q goes back to the shell
 * (apps/clock).
 *
 * At the booth, a big USB Enter key behind the same hub as the dongle
 * goes through the screens, one press each: terminal, beacon, clock and
 * the terminal again (apps/cycle, zaurus,screen-key in app.overlay).
 *
 * Holding the power key for a second, or the poweroff command, powers the
 * machine off (services/power); the power key starts it again.
 */

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <zaurus/apps/beacon/app_beacon_view.h>

int main(void)
{
    static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
    bool led_ok = gpio_is_ready_dt(&led) && (gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) == 0);

    printk("Zaurus LCD shell on %s\n", CONFIG_BOARD_TARGET);
    printk("i2c, gpio, input and device commands; Tab completes names\n");
    printk("beacon: distance to BLE beacons (USB dongle); q to go back\n");
    printk("clock [HH:MM]: clock from HH:MM (24h) if given; q to go back\n");
    printk("net iface, net http get URL, net ssh start USER@HOST (USB LAN)\n");
    printk("Fn+- @   Shift+, /   Shift+. ?   Fn+B _   Fn+E =\n");
    printk("Fn+G ;   Fn+H :   Fn+T [   Fn+Y ]   Cancel: Ctrl-C\n");

    /* Waits for the USB Bluetooth dongle; the shell works meanwhile */
    (void)app_beacon_start();

    while (led_ok) {
        (void)gpio_pin_toggle_dt(&led);
        k_msleep(500);
    }

    return 0;
}
