/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Charge service
 *
 * The Zaurus SL-C3x00 charges only while software turns the charger on, as
 * Linux's sharpsl_pm.c does for spitz. This is its charger and battery
 * monitor, with the same steps and the same raw MAX1111 codes:
 *
 * - When the AC adapter comes in (debounced 250 ms), the battery
 *   temperature and the AC voltage are checked, and the charger is pulsed
 *   off for 15 ms and turned on, with the charge LED.
 * - The charge-full signal is believed the second time it comes (each time
 *   the charger is restarted), and only within 10 minutes of the restart;
 *   otherwise the charger is restarted.
 * - Pulling the AC adapter stops charging.
 * - Every 15 s the battery voltage gives the level and the remaining
 *   percentage, from Linux's tables. On battery, a critical level powers the
 *   machine off, as does the fatal battery signal or an open battery cover.
 *
 * On the safe side, beyond Linux: a temperature or AC voltage that cannot be
 * read counts as out of range, the temperature is checked again every
 * minute while charging, and charging stops after a time limit. Any of
 * these leaves the charger off until the AC adapter is plugged in again.
 *
 * Charging while the machine sleeps is left to the power service, which
 * wakes it up from time to time to call svc_charge_poll().
 */

#include <errno.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/util.h>

#include <zaurus/services/charge/svc_charge_common.h>
#ifdef CONFIG_SVC_POWER
#include <zaurus/services/power/svc_power_common.h>
#endif

LOG_MODULE_REGISTER(svc_charge, CONFIG_SVC_CHARGE_LOG_LEVEL);

#define CHARGER_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(sharp_spitz_charger)

/* Raw MAX1111 codes, from Linux's spitz_pm.c */
#define CHARGE_ON_TEMP    0xe0
#define CHARGE_ACIN_HIGH  0x9b
#define CHARGE_ACIN_LOW   0x34
#define STATUS_HIGH_ACIN  188
#define STATUS_LOW_ACIN   178
#define STATUS_HIGH_NOAC  185
#define STATUS_LOW_NOAC   175

/* Timing, from Linux's sharpsl_pm.c */
#define AC_DEBOUNCE      K_MSEC(250)
#define FULL_DELAY       K_MSEC(500)
#define START_DELAY      K_MSEC(250)
#define BATTERY_PERIOD   K_SECONDS(15)
#define FINISH_TIME_MS   (10 * 60 * MSEC_PER_SEC)
#define CHARGE_PULSE_MS  15
#define SAMPLE_WAIT_MS   10
#define SAMPLES          5
#define VOLTAGE_TRIES    5
#define AVERAGE_SAMPLES  10

struct svc_charge_thresh {
    uint8_t voltage;
    uint8_t percent;
};

/* Linux's sharpsl_battery_levels_acin, used while charging */
static const struct svc_charge_thresh svc_charge_levels_acin[] = {
    {213, 100}, {212, 98}, {211, 95}, {210, 93}, {209, 90}, {208, 88}, {207, 85}, {206, 83},
    {205, 80}, {204, 78}, {203, 75}, {202, 73}, {201, 70}, {200, 68}, {199, 65}, {198, 63},
    {197, 60}, {196, 58}, {195, 55}, {194, 53}, {193, 50}, {192, 48}, {192, 45}, {191, 43},
    {191, 40}, {190, 38}, {190, 35}, {189, 33}, {188, 30}, {187, 28}, {186, 25}, {185, 23},
    {184, 20}, {183, 18}, {182, 15}, {181, 13}, {180, 10}, {179, 8}, {178, 5}, {0, 0},
};

/* Linux's sharpsl_battery_levels_noac */
static const struct svc_charge_thresh svc_charge_levels_noac[] = {
    {213, 100}, {212, 98}, {211, 95}, {210, 93}, {209, 90}, {208, 88}, {207, 85}, {206, 83},
    {205, 80}, {204, 78}, {203, 75}, {202, 73}, {201, 70}, {200, 68}, {199, 65}, {198, 63},
    {197, 60}, {196, 58}, {195, 55}, {194, 53}, {193, 50}, {192, 48}, {191, 45}, {190, 43},
    {189, 40}, {188, 38}, {187, 35}, {186, 33}, {185, 30}, {184, 28}, {183, 25}, {182, 23},
    {181, 20}, {180, 18}, {179, 15}, {178, 13}, {177, 10}, {176, 8}, {175, 5}, {0, 0},
};

BUILD_ASSERT(ARRAY_SIZE(svc_charge_levels_acin) == ARRAY_SIZE(svc_charge_levels_noac));

static const struct gpio_dt_spec svc_charge_ac_in = GPIO_DT_SPEC_GET(CHARGER_NODE, ac_in_gpios);
static const struct gpio_dt_spec svc_charge_full = GPIO_DT_SPEC_GET(CHARGER_NODE, charge_full_gpios);
static const struct gpio_dt_spec svc_charge_cover =
    GPIO_DT_SPEC_GET(CHARGER_NODE, battery_cover_gpios);
static const struct gpio_dt_spec svc_charge_fatal =
    GPIO_DT_SPEC_GET(CHARGER_NODE, fatal_battery_gpios);
static const struct gpio_dt_spec svc_charge_on = GPIO_DT_SPEC_GET(CHARGER_NODE, charge_on_gpios);
static const struct gpio_dt_spec svc_charge_hold = GPIO_DT_SPEC_GET(CHARGER_NODE, charge_hold_gpios);
static const struct gpio_dt_spec svc_charge_temp_on =
    GPIO_DT_SPEC_GET(CHARGER_NODE, temp_sense_gpios);
static const struct gpio_dt_spec svc_charge_led =
    GPIO_DT_SPEC_GET(DT_PHANDLE(CHARGER_NODE, charge_led), gpios);

static const struct adc_dt_spec svc_charge_adc_voltage = ADC_DT_SPEC_GET_BY_NAME(CHARGER_NODE, voltage);
static const struct adc_dt_spec svc_charge_adc_temp = ADC_DT_SPEC_GET_BY_NAME(CHARGER_NODE, temperature);
static const struct adc_dt_spec svc_charge_adc_ac = ADC_DT_SPEC_GET_BY_NAME(CHARGER_NODE, ac);

static K_KERNEL_STACK_DEFINE(svc_charge_stack, CONFIG_SVC_CHARGE_STACK_SIZE);
static struct k_work_q svc_charge_workq;

/* Owned by the work queue; copied out under the mutex */
static struct svc_charge_status svc_charge_state;
static K_MUTEX_DEFINE(svc_charge_mutex);

static int64_t svc_charge_plugged_at;
static int64_t svc_charge_started_at;
static int64_t svc_charge_temp_at;
static unsigned int svc_charge_full_count;
static bool svc_charge_fatal_queued;

static int svc_charge_average[AVERAGE_SAMPLES];
static unsigned int svc_charge_average_count;

static struct gpio_callback svc_charge_gpio_cb[4];

static void svc_charge_set_mode(enum svc_charge_mode mode)
{
    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    svc_charge_state.mode = mode;
    k_mutex_unlock(&svc_charge_mutex);
}

static int svc_charge_read(const struct adc_dt_spec *spec)
{
    int16_t sample = 0;
    struct adc_sequence seq = {
        .buffer = &sample,
        .buffer_size = sizeof(sample),
    };
    int ret;

    ret = adc_sequence_init_dt(spec, &seq);
    if (ret == 0) {
        ret = adc_read_dt(spec, &seq);
    }

    return (ret < 0) ? ret : sample;
}

/* Linux's get_select_val(): the mean of five values without the largest and smallest */
static int svc_charge_trimmed_mean(const int *val)
{
    int max = 0;
    int min = SAMPLES - 1;
    int sum = 0;

    for (int i = 1; i < SAMPLES; i++) {
        if (val[i] > val[max]) {
            max = i;
        }
    }
    for (int i = SAMPLES - 2; i >= 0; i--) {
        if (val[i] < val[min]) {
            min = i;
        }
    }
    for (int i = 0; i < SAMPLES; i++) {
        if ((i != max) && (i != min)) {
            sum += val[i];
        }
    }

    return sum / 3;
}

static bool svc_charge_ac_online(void)
{
    return gpio_pin_get_dt(&svc_charge_ac_in) == 1;
}

/* The battery temperature: 0 if in range, negative if too hot or unreadable */
static int svc_charge_check_temp(void)
{
    int val[SAMPLES];
    int temp;

    for (int i = 0; i < SAMPLES; i++) {
        k_msleep(SAMPLE_WAIT_MS);
        (void)gpio_pin_set_dt(&svc_charge_temp_on, 1);
        k_msleep(SAMPLE_WAIT_MS);
        val[i] = svc_charge_read(&svc_charge_adc_temp);
        (void)gpio_pin_set_dt(&svc_charge_temp_on, 0);
        if (val[i] < 0) {
            LOG_ERR("cannot read the battery temperature (%d)", val[i]);
            return -EIO;
        }
    }

    temp = svc_charge_trimmed_mean(val);
    svc_charge_temp_at = k_uptime_get();

    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    svc_charge_state.temperature = temp;
    k_mutex_unlock(&svc_charge_mutex);

    if (temp > CHARGE_ON_TEMP) {
        LOG_WRN("battery temperature out of range (%d)", temp);
        return -ERANGE;
    }

    return 0;
}

/* The AC adapter voltage: 0 if in range, negative if not or unreadable */
static int svc_charge_check_ac(void)
{
    int val[SAMPLES];
    int volt;

    for (int i = 0; i < SAMPLES; i++) {
        val[i] = svc_charge_read(&svc_charge_adc_ac);
        if (val[i] < 0) {
            LOG_ERR("cannot read the AC voltage (%d)", val[i]);
            return -EIO;
        }
        k_msleep(SAMPLE_WAIT_MS);
    }

    volt = svc_charge_trimmed_mean(val);

    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    svc_charge_state.ac_voltage = volt;
    k_mutex_unlock(&svc_charge_mutex);

    if ((volt > CHARGE_ACIN_HIGH) || (volt < CHARGE_ACIN_LOW)) {
        LOG_WRN("AC voltage out of range (%d)", volt);
        return -ERANGE;
    }

    return 0;
}

static void svc_charge_hw(bool on)
{
    (void)gpio_pin_set_dt(&svc_charge_on, on ? 1 : 0);
}

static void svc_charge_battery(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(svc_charge_battery_work, svc_charge_battery);

static void svc_charge_off(enum svc_charge_mode mode)
{
    svc_charge_hw(false);
    (void)gpio_pin_set_dt(&svc_charge_led, 0);
    svc_charge_set_mode(mode);
    (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_battery_work, K_NO_WAIT);
}

static void svc_charge_error(const char *why)
{
    LOG_ERR("charging stopped: %s", why);
    svc_charge_off(SVC_CHARGE_ERROR);
}

/* Linux's sharpsl_charge_toggle(): check, then restart the charger */
static void svc_charge_start(struct k_work *work)
{
    ARG_UNUSED(work);

    if (!svc_charge_ac_online()) {
        svc_charge_off(SVC_CHARGE_OFF);
        return;
    }

    if (svc_charge_check_temp() < 0) {
        svc_charge_error("battery temperature");
        return;
    }

    if (svc_charge_check_ac() < 0) {
        svc_charge_error("AC voltage");
        return;
    }

    LOG_INF("charging");
    (void)gpio_pin_set_dt(&svc_charge_led, 1);
    svc_charge_hw(false);
    k_msleep(CHARGE_PULSE_MS);
    svc_charge_hw(true);
    svc_charge_started_at = k_uptime_get();
    svc_charge_set_mode(SVC_CHARGE_ON);
}
static K_WORK_DELAYABLE_DEFINE(svc_charge_start_work, svc_charge_start);

/* AC adapter in or out, debounced */
static void svc_charge_ac(struct k_work *work)
{
    bool online = svc_charge_ac_online();

    ARG_UNUSED(work);

    svc_charge_average_count = 0U;

    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    svc_charge_state.ac_online = online;
    k_mutex_unlock(&svc_charge_mutex);

    if (online && (svc_charge_state.mode != SVC_CHARGE_ON)) {
        LOG_INF("AC adapter plugged in");
        svc_charge_full_count = 0U;
        svc_charge_plugged_at = k_uptime_get();
        svc_charge_set_mode(SVC_CHARGE_ON);
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_start_work,
                                          START_DELAY);
    } else if (!online && (svc_charge_state.mode != SVC_CHARGE_OFF)) {
        LOG_INF("AC adapter unplugged");
        (void)k_work_cancel_delayable(&svc_charge_start_work);
        svc_charge_off(SVC_CHARGE_OFF);
    }

    (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_battery_work, K_NO_WAIT);
}
static K_WORK_DELAYABLE_DEFINE(svc_charge_ac_work, svc_charge_ac);

/* Linux's sharpsl_chrg_full_timer() */
static void svc_charge_full_signal(struct k_work *work)
{
    ARG_UNUSED(work);

    if (svc_charge_state.mode != SVC_CHARGE_ON) {
        return;
    }

    svc_charge_full_count++;

    if (!svc_charge_ac_online()) {
        svc_charge_off(SVC_CHARGE_OFF);
    } else if (svc_charge_full_count < 2U) {
        LOG_DBG("charge full: once, restarting to confirm");
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_start_work, K_NO_WAIT);
    } else if ((k_uptime_get() - svc_charge_started_at) > FINISH_TIME_MS) {
        LOG_DBG("charge full: too long after the restart, restarting");
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_start_work, K_NO_WAIT);
    } else {
        LOG_INF("charge complete");
        svc_charge_off(SVC_CHARGE_DONE);
    }
}
static K_WORK_DELAYABLE_DEFINE(svc_charge_full_work, svc_charge_full_signal);

static void svc_charge_shutdown(const char *why)
{
    if (svc_charge_fatal_queued) {
        return;
    }
    svc_charge_fatal_queued = true;

    LOG_ERR("%s: powering off", why);
    svc_charge_hw(false);
#ifdef CONFIG_SVC_POWER
    svc_power_off();
#else
    sys_poweroff();
#endif
}

/* Battery cover opened or fatal battery signal */
static void svc_charge_fatal_signal(struct k_work *work)
{
    ARG_UNUSED(work);

    if (gpio_pin_get_dt(&svc_charge_cover) == 1) {
        svc_charge_shutdown("battery cover open");
    } else if (gpio_pin_get_dt(&svc_charge_fatal) == 1) {
        svc_charge_shutdown("fatal battery");
    }
}
static K_WORK_DEFINE(svc_charge_fatal_work, svc_charge_fatal_signal);

/* Linux's sharpsl_average_value(): only while the level is high */
static int svc_charge_smooth(int voltage, enum svc_charge_level level)
{
    int sum = 0;

    if (level != SVC_CHARGE_LEVEL_HIGH) {
        svc_charge_average_count = 0U;
        return voltage;
    }

    if (svc_charge_average_count == AVERAGE_SAMPLES) {
        memmove(&svc_charge_average[0], &svc_charge_average[1],
                (AVERAGE_SAMPLES - 1) * sizeof(svc_charge_average[0]));
        svc_charge_average_count--;
    }
    svc_charge_average[svc_charge_average_count++] = voltage;

    for (unsigned int i = 0; i < svc_charge_average_count; i++) {
        sum += svc_charge_average[i];
    }

    return sum / (int)svc_charge_average_count;
}

static enum svc_charge_level svc_charge_level_of(int voltage, bool charging)
{
    int high = charging ? STATUS_HIGH_ACIN : STATUS_HIGH_NOAC;
    int low = charging ? STATUS_LOW_ACIN : STATUS_LOW_NOAC;

    if (voltage >= high) {
        return SVC_CHARGE_LEVEL_HIGH;
    }

    return (voltage >= low) ? SVC_CHARGE_LEVEL_LOW : SVC_CHARGE_LEVEL_CRITICAL;
}

/* Linux's get_percentage() */
static int svc_charge_percent_of(int voltage, bool charging)
{
    const struct svc_charge_thresh *thresh =
        charging ? svc_charge_levels_acin : svc_charge_levels_noac;
    int i = ARRAY_SIZE(svc_charge_levels_acin) - 1;

    while ((i > 0) && (voltage > thresh[i].voltage)) {
        i--;
    }

    return thresh[i].percent;
}

/* Linux's sharpsl_battery_thread(), with the extra checks while charging */
static void svc_charge_battery(struct k_work *work)
{
    bool charging = svc_charge_state.mode == SVC_CHARGE_ON;
    bool online = svc_charge_ac_online();
    enum svc_charge_level level;
    int voltage = -EIO;
    int percent;

    ARG_UNUSED(work);

    if (charging && ((k_uptime_get() - svc_charge_plugged_at) >
                     ((int64_t)CONFIG_SVC_CHARGE_TIMEOUT_MIN * 60 * MSEC_PER_SEC))) {
        svc_charge_error("time limit");
        return;
    }

    if (charging && !k_work_delayable_is_pending(&svc_charge_start_work) &&
        ((k_uptime_get() - svc_charge_temp_at) >
         ((int64_t)CONFIG_SVC_CHARGE_TEMP_CHECK_S * MSEC_PER_SEC)) &&
        (svc_charge_check_temp() < 0)) {
        svc_charge_error("battery temperature");
        return;
    }

    for (int i = 0; (i < VOLTAGE_TRIES) && (voltage <= 0); i++) {
        voltage = svc_charge_read(&svc_charge_adc_voltage);
    }

    if (voltage <= 0) {
        LOG_WRN("cannot read the battery voltage");
        voltage = svc_charge_levels_noac[0].voltage;
    }

    voltage = svc_charge_smooth(voltage, svc_charge_state.level);
    level = svc_charge_level_of(voltage, charging);
    percent = svc_charge_percent_of(voltage, charging);

    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    svc_charge_state.ac_online = online;
    /* A falling battery tends to creep back up: do not follow it upwards */
    if (online || (level == SVC_CHARGE_LEVEL_HIGH) || (percent <= svc_charge_state.percent)) {
        svc_charge_state.voltage = voltage;
        svc_charge_state.level = level;
        svc_charge_state.percent = percent;
    }
    level = svc_charge_state.level;
    k_mutex_unlock(&svc_charge_mutex);

    LOG_DBG("battery %d, level %d, %d%%", voltage, level, percent);

    if (!online && (level == SVC_CHARGE_LEVEL_CRITICAL)) {
        svc_charge_shutdown("battery critical");
    }

    (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_battery_work,
                                      BATTERY_PERIOD);
}

void svc_charge_get_status(struct svc_charge_status *status)
{
    k_mutex_lock(&svc_charge_mutex, K_FOREVER);
    *status = svc_charge_state;
    status->charging_s = (svc_charge_state.mode == SVC_CHARGE_ON)
                             ? (uint32_t)((k_uptime_get() - svc_charge_plugged_at) /
                                          MSEC_PER_SEC)
                             : 0U;
    k_mutex_unlock(&svc_charge_mutex);
}

bool svc_charge_is_charging(void)
{
    return svc_charge_state.mode == SVC_CHARGE_ON;
}

void svc_charge_poll(void)
{
    struct k_work_sync sync;

    /* The adapter may have come or gone while asleep */
    if (svc_charge_ac_online() != svc_charge_state.ac_online) {
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_ac_work, K_NO_WAIT);
        (void)k_work_flush_delayable(&svc_charge_ac_work, &sync);
    }

    /*
     * The power service goes back to sleep after this, and the delayed work
     * would not run before the next wake-up: start or check the charger now
     */
    (void)k_work_flush_delayable(&svc_charge_start_work, &sync);
    (void)k_work_flush_delayable(&svc_charge_full_work, &sync);

    (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_battery_work, K_NO_WAIT);
    (void)k_work_flush_delayable(&svc_charge_battery_work, &sync);
}

static void svc_charge_gpio_event(const struct device *port, struct gpio_callback *cb,
                                  gpio_port_pins_t pins)
{
    ARG_UNUSED(port);
    ARG_UNUSED(pins);

    if (cb == &svc_charge_gpio_cb[0]) {
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_ac_work, AC_DEBOUNCE);
    } else if (cb == &svc_charge_gpio_cb[1]) {
        /* After any AC change, as in Linux */
        (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_full_work, FULL_DELAY);
    } else {
        (void)k_work_submit_to_queue(&svc_charge_workq, &svc_charge_fatal_work);
    }
}

static int svc_charge_input(const struct gpio_dt_spec *spec, gpio_flags_t edge,
                            struct gpio_callback *cb)
{
    int ret = gpio_pin_configure_dt(spec, GPIO_INPUT);

    if (ret == 0) {
        gpio_init_callback(cb, svc_charge_gpio_event, BIT(spec->pin));
        ret = gpio_add_callback_dt(spec, cb);
    }
    if (ret == 0) {
        ret = gpio_pin_interrupt_configure_dt(spec, edge);
    }

    return ret;
}

static int svc_charge_init(void)
{
    const struct adc_dt_spec *adcs[] = {
        &svc_charge_adc_voltage, &svc_charge_adc_temp, &svc_charge_adc_ac,
    };
    int ret;

    /* Charger off until the checks have passed */
    ret = gpio_pin_configure_dt(&svc_charge_on, GPIO_OUTPUT_INACTIVE);
    if (ret == 0) {
        ret = gpio_pin_configure_dt(&svc_charge_hold, GPIO_OUTPUT_INACTIVE);
    }
    if (ret == 0) {
        ret = gpio_pin_configure_dt(&svc_charge_temp_on, GPIO_OUTPUT_INACTIVE);
    }
    if (ret == 0) {
        ret = gpio_pin_configure_dt(&svc_charge_led, GPIO_OUTPUT_INACTIVE);
    }
    if (ret != 0) {
        LOG_ERR("cannot set up the charger outputs (%d)", ret);
        return ret;
    }

    for (size_t i = 0; i < ARRAY_SIZE(adcs); i++) {
        if (!adc_is_ready_dt(adcs[i])) {
            LOG_ERR("ADC not ready");
            return -ENODEV;
        }
        ret = adc_channel_setup_dt(adcs[i]);
        if (ret != 0) {
            LOG_ERR("cannot set up ADC channel %u (%d)", adcs[i]->channel_id, ret);
            return ret;
        }
    }

    svc_charge_state.mode = SVC_CHARGE_OFF;
    svc_charge_state.level = SVC_CHARGE_LEVEL_HIGH;
    svc_charge_state.percent = 100U;

    k_work_queue_start(&svc_charge_workq, svc_charge_stack,
                       K_KERNEL_STACK_SIZEOF(svc_charge_stack), CONFIG_SVC_CHARGE_PRIORITY,
                       &(struct k_work_queue_config){.name = "svc_charge"});

    ret = svc_charge_input(&svc_charge_ac_in, GPIO_INT_EDGE_BOTH, &svc_charge_gpio_cb[0]);
    if (ret == 0) {
        ret = svc_charge_input(&svc_charge_full, GPIO_INT_EDGE_TO_ACTIVE, &svc_charge_gpio_cb[1]);
    }
    if (ret == 0) {
        ret = svc_charge_input(&svc_charge_cover, GPIO_INT_EDGE_TO_ACTIVE, &svc_charge_gpio_cb[2]);
    }
    if (ret == 0) {
        ret = svc_charge_input(&svc_charge_fatal, GPIO_INT_EDGE_TO_ACTIVE, &svc_charge_gpio_cb[3]);
    }
    if (ret != 0) {
        LOG_ERR("cannot set up the charger inputs (%d)", ret);
        return ret;
    }

    /* As Linux's probe: look at the adapter shortly after start */
    (void)k_work_reschedule_for_queue(&svc_charge_workq, &svc_charge_ac_work, AC_DEBOUNCE);

    return 0;
}
SYS_INIT(svc_charge_init, APPLICATION, CONFIG_SVC_CHARGE_INIT_PRIORITY);

#ifdef CONFIG_SHELL
static const char *const svc_charge_mode_names[] = {
    [SVC_CHARGE_OFF] = "not charging",
    [SVC_CHARGE_ON] = "charging",
    [SVC_CHARGE_DONE] = "charged",
    [SVC_CHARGE_ERROR] = "error",
};

static const char *const svc_charge_level_names[] = {
    [SVC_CHARGE_LEVEL_HIGH] = "high",
    [SVC_CHARGE_LEVEL_LOW] = "low",
    [SVC_CHARGE_LEVEL_CRITICAL] = "critical",
};

static int svc_charge_shellcmd(const struct shell *sh, size_t argc, char **argv)
{
    struct svc_charge_status st;

    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    svc_charge_get_status(&st);

    shell_print(sh, "AC adapter: %s, %s", st.ac_online ? "on" : "off",
                svc_charge_mode_names[st.mode]);
    shell_print(sh, "Battery: %u%% (%s), voltage code %d", st.percent,
                svc_charge_level_names[st.level], st.voltage);
    shell_print(sh, "Last checks: temperature code %d (limit %d), AC code %d (%d-%d)",
                st.temperature, CHARGE_ON_TEMP, st.ac_voltage, CHARGE_ACIN_LOW,
                CHARGE_ACIN_HIGH);
    if (st.mode == SVC_CHARGE_ON) {
        shell_print(sh, "Charging for %u s (limit %u min)", st.charging_s,
                    CONFIG_SVC_CHARGE_TIMEOUT_MIN);
    }

    return 0;
}
SHELL_CMD_REGISTER(battery, NULL, "Show the battery and charger state", svc_charge_shellcmd);
#endif /* CONFIG_SHELL */
