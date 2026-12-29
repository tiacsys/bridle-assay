/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* For on_exit() of the C library of the PC. */
#define _DEFAULT_SOURCE

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "nsi_timer_model.h"
#include "nsi_tracing.h"
#include "script_file_bottom.h"

#define SIZE_LIMIT        (1024 * 1024)
#define DEFAULT_TIMEOUT_S 60
#define MAX_TIMEOUT_S     1000000

static struct termios terminal;
static int has_terminal;
static int limit_code;
static int not_ended_code;
static unsigned int timeout_s = DEFAULT_TIMEOUT_S;
static int script_done;
static int write_failed;

/* exit() calls this. Whatever ends the process: 0 only if the script is done. */
static void check_done(int status, void *argument)
{
	(void)argument;

	if (status == 0 && !script_done) {
		fprintf(stderr, "the process ended before the script\n");
		fflush(NULL);
		_exit(not_ended_code);
	}
}

void script_file_bottom_prepare(int code)
{
	static int prepared;

	hwtimer_set_real_time_mode(false);
	if (prepared) {
		return;
	}
	prepared = 1;
	not_ended_code = code;
	has_terminal = tcgetattr(STDIN_FILENO, &terminal) == 0;
	(void)on_exit(check_done, NULL);
}

void script_file_bottom_parse_timeout(const char *text)
{
	char *end;
	unsigned long value;

	errno = 0;
	value = strtoul(text, &end, 10);
	/* strtoul() accepts a sign and spaces: refuse them. */
	if (text[0] < '0' || text[0] > '9' || *end != '\0' || errno != 0 || value > MAX_TIMEOUT_S) {
		nsi_print_error_and_exit("--script-timeout must be a whole number of seconds "
					 "from 0 to %d, not '%s'\n",
					 MAX_TIMEOUT_S, text);
	}
	timeout_s = (unsigned int)value;
}

int script_file_bottom_done(void)
{
	script_done = 1;
	if (fflush(stdout) != 0 || ferror(stdout)) {
		write_failed = 1;
	}

	return write_failed ? -1 : 0;
}

char *script_file_bottom_read(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	const char *reason = NULL;
	char *text = NULL;

	if (file == NULL) {
		reason = strerror(errno);
	} else {
		text = malloc(SIZE_LIMIT + 1);
		if (text == NULL) {
			reason = "no memory";
		} else {
			*size = fread(text, 1, SIZE_LIMIT + 1, file);
			if (ferror(file)) {
				reason = strerror(errno);
			} else if (*size > SIZE_LIMIT) {
				reason = "larger than 1 MiB";
			}
		}
		fclose(file);
	}

	if (reason != NULL) {
		fprintf(stderr, "cannot read the script %s: %s\n", path, reason);
		free(text);
		return NULL;
	}

	return text;
}

/*
 * A script that never sleeps lets no simulated time pass, and native_sim then
 * does not handle signals. Thus end the process here, and use only functions
 * that are safe in a signal handler.
 */
static void end_process(int number)
{
	static const char message[] = "the script did not end in time\n";

	/* A background job must not stop here, it must end. */
	(void)signal(SIGTTOU, SIG_IGN);
	if (has_terminal) {
		(void)tcsetattr(STDIN_FILENO, TCSANOW, &terminal);
	}

	if (number == SIGALRM) {
		(void)!write(STDERR_FILENO, message, sizeof(message) - 1);
		_exit(limit_code);
	}

	_exit(128 + number);
}

void script_file_bottom_guard(int code)
{
	struct sigaction action = {.sa_handler = end_process};
	static const int signals[] = {SIGALRM, SIGINT, SIGTERM, SIGHUP};
	sigset_t mask;

	limit_code = code;
	(void)sigemptyset(&mask);
	for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++) {
		(void)sigaction(signals[i], &action, NULL);
		(void)sigaddset(&mask, signals[i]);
	}
	/* The parent process can have blocked them. */
	(void)sigprocmask(SIG_UNBLOCK, &mask, NULL);

	(void)alarm(timeout_s);
}

void script_file_bottom_print(int to_stderr, const char *line)
{
	FILE *stream = to_stderr ? stderr : stdout;

	if (fprintf(stream, "%s\n", line) < 0 || fflush(stream) != 0) {
		write_failed = 1;
	}
}
