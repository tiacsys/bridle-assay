/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Run a script from a file of the PC: zephyr.exe --script=<file>. The process
 * ends with the script, and its exit code tells how the script ended.
 */

#include <string.h>

#include <zephyr/init.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/printk.h>

#include <bridle/script/script.h>

#include <cmdline.h>
#include <posix_board_if.h>
#include <posix_native_task.h>

#include "script_file.h"
#include "script_file_bottom.h"

/* Exit codes, see the manual. */
enum {
	EXIT_DONE = 0,
	EXIT_FAILED = 1,
	EXIT_NO_FILE = 2,
	EXIT_STOPPED = 3,
	EXIT_ABORTED = 4,
	EXIT_TIMEOUT = 5,
};

static char *path;
static char *timeout_text;
static struct script file_script;

static void option_found(char *argv, int offset)
{
	ARG_UNUSED(argv);
	ARG_UNUSED(offset);

	script_file_bottom_prepare(EXIT_TIMEOUT);
}

static void timeout_found(char *argv, int offset)
{
	ARG_UNUSED(argv);
	ARG_UNUSED(offset);

	script_file_bottom_parse_timeout(timeout_text);
}

static void add_options(void)
{
	static struct args_struct_t options[] = {
		{
			.option = "script",
			.name = "file",
			.type = 's',
			.dest = &path,
			.call_when_found = option_found,
			.descript = "Run this script, then end. It runs faster than real time, "
				    "unless --rt follows",
		},
		{
			.option = "script-timeout",
			.name = "seconds",
			.type = 's',
			.dest = &timeout_text,
			.call_when_found = timeout_found,
			.descript = "End after this time of the PC if the script of --script "
				    "did not end. Default: 60, no limit: 0",
		},
		ARG_TABLE_ENDMARKER,
	};

	native_add_command_line_opts(options);
}

NATIVE_TASK(add_options, PRE_BOOT_1, 1);

/* The time limit and the signals count before the file is read. */
static void guard(void)
{
	if (path != NULL) {
		script_file_bottom_guard(EXIT_TIMEOUT);
	}
}

NATIVE_TASK(guard, PRE_BOOT_3, 1);

/*
 * With --script, stdout is for the output of the script only. Without this,
 * log messages and printk() go there too, and Bridle's script shell writes
 * with printk() the output of a script that no shell started: each line came
 * twice. The shell still gets all messages.
 */
static int quiet_stdout(void)
{
	const struct log_backend *backend = log_backend_get_by_name("log_backend_native_posix");

	if (path != NULL && backend != NULL) {
		log_backend_disable(backend);
	}

	return 0;
}

SYS_INIT(quiet_stdout, APPLICATION, 0);

static void output(const struct script *script, const char *line)
{
	if (script == &file_script) {
		script_file_bottom_print(0, line);
	}
}

static void ended(const struct script_report *report)
{
	static const int codes[] = {
		[SCRIPT_DONE] = EXIT_DONE,
		[SCRIPT_FAILED] = EXIT_FAILED,
		[SCRIPT_STOPPED] = EXIT_STOPPED,
		[SCRIPT_ABORTED] = EXIT_ABORTED,
	};
	char line[CONFIG_SCRIPT_MESSAGE_SIZE + 64];

	if (report->script != &file_script) {
		return;
	}

	if (report->message[0] != '\0') {
		script_file_bottom_print(1, report->message);
	}
	snprintk(line, sizeof(line), "script %s: %s", file_script.name,
		 script_result_name(report->result));
	script_file_bottom_print(1, line);

	if (report->result == SCRIPT_DONE && script_file_bottom_done() != 0) {
		script_file_bottom_print(1, "cannot write the output");
		posix_exit(EXIT_FAILED);
	}
	posix_exit(codes[report->result]);
}

SCRIPT_LISTENER_DEFINE(script_file_listener, output, ended);

void script_file_start(void)
{
	const char *slash;

	if (path == NULL) {
		return;
	}

	file_script.text = script_file_bottom_read(path, &file_script.size);
	if (file_script.text == NULL) {
		posix_exit(EXIT_NO_FILE);
	}

	/* Error messages show the name. A long path would cut them off. */
	slash = strrchr(path, '/');
	file_script.name = slash != NULL ? slash + 1 : path;

	if (script_start(&file_script) != 0) {
		script_file_bottom_print(1, "cannot start the script");
		posix_exit(EXIT_FAILED);
	}
}
