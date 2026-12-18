/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Power service
 *
 * Holding the power key, or the "power off" shell command, powers the
 * machine off; the boot loader starts it again on the power key. The USB
 * host port loses its 5 V supply first.
 *
 * With SVC_POWER_SLEEP, a short press of the power key, or "power sleep",
 * puts the machine in the PXA27x standby mode with the backlight and the
 * USB supply off, until the power key is pressed again. It wakes up on the
 * RTC every SVC_POWER_CHARGE_CHECK_S to let the charge service look at the
 * AC adapter and the battery, as Linux's sharpsl_pm does, since plugging the
 * adapter in cannot wake the machine, and goes back to sleep. The uptime
 * stands still while asleep; the RTC does not.
 *
 * With SVC_POWER_LID, closing the lid turns the backlight off and opening
 * it turns it back on.
 */

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/led.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/timeutil.h>
#include <zephyr/sys/util.h>
#include <time.h>

#ifdef CONFIG_SVC_POWER_SLEEP
#include <zephyr/drivers/rtc.h>
#include <zephyr/pm/pm.h>
#include <soc.h>
#endif

#include <zaurus/services/power/svc_power_common.h>
#ifdef CONFIG_SVC_CHARGE
#include <zaurus/services/charge/svc_charge_common.h>
#endif
#ifdef CONFIG_SVC_POWER_SLEEP_TRACE
#include <stdarg.h>
#include <stdio.h>
#include <zaurus/drivers/term/drv_term_common.h>
#endif

LOG_MODULE_REGISTER(svc_power, CONFIG_SVC_POWER_LOG_LEVEL);

#define POWER_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(sharp_spitz_power)

#define POWER_KEY_HOLD K_MSEC(CONFIG_SVC_POWER_KEY_HOLD_MS)

/* Key events this soon after waking up belong to the press that woke us */
#define WAKE_KEY_MS 500

#if DT_NODE_EXISTS(POWER_NODE)
static const struct gpio_dt_spec svc_power_usb_vbus = GPIO_DT_SPEC_GET(POWER_NODE, usb_vbus_gpios);
static const struct device *const svc_power_backlight = DEVICE_DT_GET(DT_PHANDLE(POWER_NODE, backlight));
#endif

static K_MUTEX_DEFINE(svc_power_mutex);
static bool svc_power_lid_shut;
static bool svc_power_asleep;

static void svc_power_usb(bool on)
{
#if DT_NODE_EXISTS(POWER_NODE)
    (void)gpio_pin_set_dt(&svc_power_usb_vbus, on ? 1 : 0);
#else
    ARG_UNUSED(on);
#endif
}

static void svc_power_light(bool on)
{
#if DT_NODE_EXISTS(POWER_NODE)
    if (device_is_ready(svc_power_backlight)) {
        (void)led_set_brightness(svc_power_backlight, 0,
                                 on ? CONFIG_SVC_POWER_BACKLIGHT_PERCENT : 0);
    }
#else
    ARG_UNUSED(on);
#endif
}

void svc_power_off(void)
{
    LOG_INF("powering off; press the power key to start again");
    svc_power_usb(false);
    /* The log is deferred: flush it first */
    log_panic();
    sys_poweroff();
}

void svc_power_reboot(void)
{
    LOG_INF("rebooting");
    svc_power_usb(false);
    log_panic();
    sys_reboot(SYS_REBOOT_COLD);
}

#ifdef CONFIG_SVC_POWER_SLEEP

static const struct device *const svc_power_rtc = DEVICE_DT_GET(DT_ALIAS(rtc));

static K_SEM_DEFINE(svc_power_woke, 0, 1);
static int64_t svc_power_woke_at = -1;

static void svc_power_state_exit(enum pm_state state)
{
    if (state == PM_STATE_STANDBY) {
        k_sem_give(&svc_power_woke);
    }
}

static struct pm_notifier svc_power_notifier = {
    .state_exit = svc_power_state_exit,
};

/* An RTC alarm the given number of seconds from now */
static int svc_power_alarm_in(uint32_t secs)
{
    struct rtc_time tm;
    time_t t;
    int ret;

    ret = rtc_get_time(svc_power_rtc, &tm);
    if (ret < 0) {
        return ret;
    }

    t = timeutil_timegm(rtc_time_to_tm(&tm)) + secs;
    (void)gmtime_r(&t, rtc_time_to_tm(&tm));

    return rtc_alarm_set_time(svc_power_rtc, 0,
                              RTC_ALARM_TIME_MASK_SECOND | RTC_ALARM_TIME_MASK_MINUTE |
                                  RTC_ALARM_TIME_MASK_HOUR | RTC_ALARM_TIME_MASK_MONTHDAY |
                                  RTC_ALARM_TIME_MASK_MONTH | RTC_ALARM_TIME_MASK_YEAR,
                              &tm);
}

/*
 * Straight to the display, not through the log, so that it shows even if
 * the kernel stops running threads
 */
static void svc_power_trace(const char *fmt, ...)
{
#ifdef CONFIG_SVC_POWER_SLEEP_TRACE
    char buf[96];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    drv_term_write(buf, MIN((size_t)len, sizeof(buf) - 1U));
#else
    ARG_UNUSED(fmt);
#endif
}

/* The OS timer count, and whether it moves */
static void svc_power_trace_timer(const char *when)
{
#ifdef CONFIG_SVC_POWER_SLEEP_TRACE
    uint32_t a = k_cycle_get_32();
    uint32_t b;

    for (volatile uint32_t i = 0U; i < 100000U; i++) {
    }
    b = k_cycle_get_32();
    svc_power_trace("[%s] OSCR %08x +%u, uptime %lld ms\r\n", when, a, b - a, k_uptime_get());
#else
    ARG_UNUSED(when);
#endif
}

/* One standby, until a wake-up source fires; returns what woke us */
static void svc_power_standby(struct pxa_pm_wakeup *cause)
{
    const struct pm_state_info standby = {.state = PM_STATE_STANDBY};

    k_sem_reset(&svc_power_woke);
    (void)pm_state_force(0, &standby);
    /* The idle thread enters standby once nothing else runs */
    (void)k_sem_take(&svc_power_woke, K_FOREVER);
    pxa_pm_get_wake_cause(cause);

    if (IS_ENABLED(CONFIG_SVC_POWER_SLEEP_TRACE)) {
        svc_power_trace("[wake] pwer %08x pkwr %08x\r\n", cause->pwer, cause->pkwr);
        svc_power_trace_timer("wake");

        /* Hangs here if the kernel tick did not come back */
        svc_power_trace("[wake] k_msleep(20)...");
        k_msleep(20);
        svc_power_trace(" ok, uptime %lld ms\r\n", k_uptime_get());
    }
}

void svc_power_sleep(void)
{
    const struct pxa_pm_wakeup wakeup = {
        .pwer = PXA_PWER_RTC,
        .pkwr = PXA_PKWR_GPIO95,
    };
    struct pxa_pm_wakeup cause;
    bool alarm;
    int ret;

    k_mutex_lock(&svc_power_mutex, K_FOREVER);
    svc_power_asleep = true;

    LOG_INF("sleeping; press the power key to wake up");
    log_flush();
    /* Traced, the screen stays lit so that the trace can be read */
    if (!IS_ENABLED(CONFIG_SVC_POWER_SLEEP_TRACE)) {
        svc_power_light(false);
    }
    svc_power_usb(false);
    pxa_pm_set_wakeup(&wakeup);

    while (true) {
        ret = svc_power_alarm_in(CONFIG_SVC_POWER_CHARGE_CHECK_S);
        alarm = ret == 0;
        if (!alarm) {
            LOG_WRN("no RTC alarm (%d): charging will not be looked after", ret);
        }

        svc_power_trace_timer("sleep");
        svc_power_standby(&cause);

        if (alarm) {
            (void)rtc_alarm_set_time(svc_power_rtc, 0, 0, NULL);
        }

        if ((cause.pkwr & PXA_PKWR_GPIO95) != 0U) {
            break;
        }

        if (alarm && ((cause.pwer & PXA_PWER_RTC) != 0U)) {
            /* Woken only to look after the charger */
#ifdef CONFIG_SVC_CHARGE
            svc_charge_poll();
            svc_power_trace("[rtc] charge polled\r\n");
#endif
            continue;
        }

        /* Anything else: stay up */
        break;
    }

    svc_power_woke_at = k_uptime_get();
    svc_power_usb(true);
    if (!svc_power_lid_shut) {
        svc_power_light(true);
    }
    svc_power_trace("[wake] light on\r\n");
#ifdef CONFIG_SVC_CHARGE
    svc_charge_poll();
    svc_power_trace("[wake] charge polled\r\n");
#endif
    LOG_INF("awake (pwer %08x pkwr %08x)", cause.pwer, cause.pkwr);

    svc_power_asleep = false;
    k_mutex_unlock(&svc_power_mutex);
}

static void svc_power_sleep_work(struct k_work *work)
{
    ARG_UNUSED(work);

    svc_power_sleep();
}
static K_WORK_DEFINE(svc_power_sleepwork, svc_power_sleep_work);

/* Its own queue, so that the system one stays free while asleep */
static K_KERNEL_STACK_DEFINE(svc_power_stack, CONFIG_SVC_POWER_STACK_SIZE);
static struct k_work_q svc_power_workq;

#endif /* CONFIG_SVC_POWER_SLEEP */

static void svc_power_keyheld(struct k_work *work)
{
    ARG_UNUSED(work);

    svc_power_off();
}
static K_WORK_DELAYABLE_DEFINE(svc_power_keywork, svc_power_keyheld);

static bool svc_power_after_wake(void)
{
#ifdef CONFIG_SVC_POWER_SLEEP
    return (svc_power_woke_at >= 0) && ((k_uptime_get() - svc_power_woke_at) < WAKE_KEY_MS);
#else
    return false;
#endif
}

static void svc_power_key(int32_t value)
{
    static bool ignore;

    if (value != 0) {
        /* The press that woke us up does nothing more */
        ignore = svc_power_asleep || svc_power_after_wake();
        if (!ignore) {
            (void)k_work_schedule(&svc_power_keywork, POWER_KEY_HOLD);
        }
        return;
    }

    /* Released before the hold time: a short press */
    if ((k_work_cancel_delayable(&svc_power_keywork) == 0) && !ignore &&
        !svc_power_asleep && !svc_power_after_wake()) {
#ifdef CONFIG_SVC_POWER_SLEEP
        (void)k_work_submit_to_queue(&svc_power_workq, &svc_power_sleepwork);
#endif
    }
    ignore = false;
}

static void svc_power_lid(int32_t value)
{
    svc_power_lid_shut = value != 0;

    if (IS_ENABLED(CONFIG_SVC_POWER_LID) && !svc_power_asleep) {
        svc_power_light(!svc_power_lid_shut);
    }
}

static void svc_power_input(struct input_event *evt, void *user_data)
{
    ARG_UNUSED(user_data);

    if ((evt->type == INPUT_EV_KEY) && (evt->code == INPUT_KEY_POWER)) {
        svc_power_key(evt->value);
    } else if ((evt->type == INPUT_EV_SW) && (evt->code == INPUT_SW_LID)) {
        svc_power_lid(evt->value);
    }
}
INPUT_CALLBACK_DEFINE(NULL, svc_power_input, NULL);

static int svc_power_init(void)
{
#if DT_NODE_EXISTS(POWER_NODE)
    /* The board turned the USB supply on; keep it so, now through the GPIO driver */
    if (gpio_is_ready_dt(&svc_power_usb_vbus)) {
        (void)gpio_pin_configure_dt(&svc_power_usb_vbus, GPIO_OUTPUT_ACTIVE);
    }
#endif
#ifdef CONFIG_SVC_POWER_SLEEP
    pm_notifier_register(&svc_power_notifier);
    k_work_queue_start(&svc_power_workq, svc_power_stack,
                       K_KERNEL_STACK_SIZEOF(svc_power_stack), CONFIG_SVC_POWER_PRIORITY,
                       &(struct k_work_queue_config){.name = "svc_power"});
#endif

    return 0;
}
SYS_INIT(svc_power_init, APPLICATION, CONFIG_SVC_POWER_INIT_PRIORITY);

#ifdef CONFIG_SHELL
static int svc_power_cmd_off(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(sh);
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    svc_power_off();

    return 0;
}

static int svc_power_cmd_reboot(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(sh);
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    svc_power_reboot();

    return 0;
}

#ifdef CONFIG_SVC_POWER_SLEEP
static int svc_power_cmd_sleep(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    shell_print(sh, "Sleeping; press the power key to wake up");
    /* From the work queue, so that the shell thread can go idle */
    (void)k_work_submit_to_queue(&svc_power_workq, &svc_power_sleepwork);

    return 0;
}
#endif

SHELL_STATIC_SUBCMD_SET_CREATE(svc_power_cmds,
    SHELL_CMD(off, NULL, "Power the machine off", svc_power_cmd_off),
    SHELL_CMD(reboot, NULL, "Reboot through the boot loader", svc_power_cmd_reboot),
#ifdef CONFIG_SVC_POWER_SLEEP
    SHELL_CMD(sleep, NULL, "Sleep until the power key is pressed", svc_power_cmd_sleep),
#endif
    SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(power, &svc_power_cmds, "Power off, reboot or sleep", NULL);
SHELL_CMD_REGISTER(poweroff, NULL, "Power the machine off", svc_power_cmd_off);
#endif /* CONFIG_SHELL */
