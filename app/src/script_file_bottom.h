/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The part of --script that uses the PC. It is built with the runner of
 * native_sim, not with Zephyr.
 */

#ifndef APP_SCRIPT_FILE_BOTTOM_H_
#define APP_SCRIPT_FILE_BOTTOM_H_

#include <stddef.h>

/*
 * Run as fast as possible and keep the settings of the terminal. From now on,
 * the process does not end with 0 before script_file_bottom_done().
 */
void script_file_bottom_prepare(int not_ended_code);

/* Check the value of --script-timeout. Ends the process if it is not valid. */
void script_file_bottom_parse_timeout(const char *text);

/* Read a file. Returns NULL after a message if this is not possible. */
char *script_file_bottom_read(const char *path, size_t *size);

/*
 * End the process with `code` after the time limit of PC time, and with
 * 128 + the signal number on a signal.
 */
void script_file_bottom_guard(int code);

/*
 * The script ended with "done". Returns 0, or -1 if a line of output could not
 * be written.
 */
int script_file_bottom_done(void);

/* Write one line to stdout or stderr. */
void script_file_bottom_print(int to_stderr, const char *line);

#endif /* APP_SCRIPT_FILE_BOTTOM_H_ */
