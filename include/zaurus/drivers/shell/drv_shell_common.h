/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZAURUS_INCLUDE_ZAURUS_DRIVERS_SHELL_DRV_SHELL_COMMON_H_
#define ZAURUS_INCLUDE_ZAURUS_DRIVERS_SHELL_DRV_SHELL_COMMON_H_

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Type text into the shell
 *
 * The text goes to the shell's input as if it had been typed on the
 * keyboard, control characters included: "\x15" (Ctrl-U) clears the line,
 * "\r" runs it. What does not fit in the input buffer is dropped.
 *
 * @param text Text to type
 */
void drv_shell_type(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* ZAURUS_INCLUDE_ZAURUS_DRIVERS_SHELL_DRV_SHELL_COMMON_H_ */
