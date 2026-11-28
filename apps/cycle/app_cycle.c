/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Screen key: terminal, beacon, clock, terminal again
 *
 * The zaurus,screen-key chosen node names the input device whose keys move
 * on to the next screen, any key of it, on its press. The shell and the
 * clock leave that device's keys alone. A press soon after the last one is
 * ignored, so that a key hit hard or twice does not skip a screen.
 *
 * At the terminal, the press types Ctrl-U (clear the line), the command of
 * the next view and Enter into the shell, so that the command shows at the
 * prompt as if typed. In a view, it is left for the view to take with
 * app_cycle_pressed().
 */

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <zaurus/apps/clock/app_clock_view.h>
#include <zaurus/apps/cycle/app_cycle.h>
#include <zaurus/drivers/shell/drv_shell_common.h>

/* Presses this soon after the last one are ignored */
#define APP_CYCLE_LOCKOUT_MS 500

/* The screen up, enum app_cycle_view */
static atomic_t app_cycle_view = ATOMIC_INIT(APP_CYCLE_TERMINAL);

/* A press waiting for the view to take it */
static atomic_t app_cycle_pending;

void app_cycle_show(enum app_cycle_view view)
{
    /* A press meant for the screen before does not carry over */
    if (atomic_set(&app_cycle_view, view) != view) {
        atomic_clear(&app_cycle_pending);
    }
}

bool app_cycle_pressed(void)
{
    return atomic_cas(&app_cycle_pending, 1, 0);
}

int app_cycle_onward(const struct shell *sh, enum app_cycle_view view)
{
    ARG_UNUSED(sh);

    switch (view) {
#ifdef CONFIG_LVGL
    case APP_CYCLE_BEACON:
        return app_clock_show(sh);
#endif
    default:
        return -ENOENT;
    }
}

#if DT_HAS_CHOSEN(zaurus_screen_key)

/* The command that brings up the first view from the terminal */
#if defined(CONFIG_SVC_BEACON)
#define APP_CYCLE_FIRST APP_CYCLE_BEACON
#define APP_CYCLE_FIRST_CMD "beacon"
#elif defined(CONFIG_LVGL)
#define APP_CYCLE_FIRST APP_CYCLE_CLOCK
#define APP_CYCLE_FIRST_CMD "clock"
#endif

static void app_cycle_keyevent(struct input_event *evt, void *user_data)
{
    static int64_t last;
    int64_t now = k_uptime_get();

    ARG_UNUSED(user_data);

    if (evt->type != INPUT_EV_KEY || evt->value != 1) {
        return;
    }

    if (last != 0 && (now - last) < APP_CYCLE_LOCKOUT_MS) {
        return;
    }

    last = now;

    if (atomic_get(&app_cycle_view) != APP_CYCLE_TERMINAL) {
        atomic_set(&app_cycle_pending, 1);
        return;
    }

#ifdef APP_CYCLE_FIRST
    /*
     * The view is up as far as the key is concerned, so that a press while
     * the command starts moves on from it rather than typing it again
     */
    atomic_set(&app_cycle_view, APP_CYCLE_FIRST);
    drv_shell_type("\x15" APP_CYCLE_FIRST_CMD "\r");
#endif
}

INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_CHOSEN(zaurus_screen_key)), app_cycle_keyevent, NULL);

#endif /* DT_HAS_CHOSEN(zaurus_screen_key) */
