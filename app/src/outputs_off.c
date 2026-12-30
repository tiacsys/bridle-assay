/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The application switches the outputs off when a script did not end as it
 * should. The script cannot do this alone: its teardown() does not run after
 * "script abort" and can fail itself. The heater does not know about scripts.
 */

#include <zephyr/logging/log.h>

#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/pump.h>
#ifdef CONFIG_BRIDLE_ASSAY_MEASURE
#include <bridle_assay/measure.h>
#endif

LOG_MODULE_DECLARE(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

static void pump_outputs_off(const struct script_report *report)
{
#ifdef CONFIG_BRIDLE_ASSAY_PUMP
	int rc = pump_stop();

	if (rc != 0) {
		LOG_ERR("cannot stop the pump after %s: %d", report->script->name, rc);
	}
#endif
}

/* Not an output. But a recording that still runs would refuse the next one. */
static void end_recording(void)
{
#ifdef CONFIG_BRIDLE_ASSAY_MEASURE
	measure_stop();
#endif
}

static void heater_outputs_off(const struct script_report *report)
{
#ifdef CONFIG_BRIDLE_ASSAY_HEATER
	int rc = heater_off();

	if (rc != 0) {
		LOG_ERR("cannot switch the heater off after %s: %d", report->script->name, rc);
		return;
	}
	LOG_WRN("heater switched off after the %s of %s (%s)", report->prompt ? "prompt" : "script",
		report->script->name, script_result_name(report->result));
#endif
}

static void ended(const struct script_report *report)
{
	/*
	 * After a normal end, the script decides what stays on. A prompt ends as
	 * "done" too, but then nobody is left to switch off.
	 */
	if (report->result == SCRIPT_DONE && !report->prompt) {
		return;
	}

	/* Each output on its own: the one that fails does not keep the other on. */
	pump_outputs_off(report);
	heater_outputs_off(report);
	end_recording();
}

/* The name sorts before the listeners that can end the process. */
SCRIPT_LISTENER_DEFINE(app_outputs_off, NULL, ended);
