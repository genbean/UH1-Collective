/*
  pipeline.cpp - one pass of the logic, from raw inputs to report data

  Part of HeliSR. Copyright (C) 2026 HeliSR contributors.
  Licensed under the GNU General Public License v3 or later; see LICENSE.

  The order follows FreeJoy's: the physical inputs (axis-to-button ranges come
  from the previous pass's axes), encoders, debounce, logical buttons, axes
  (whose buttons use the logical states), LEDs.
*/

#include <string.h>
#include "pipeline.h"
#include "logic.h"

void pipeline_init(void)
{
	buttons_init();
	axes_init();
	leds_init();
}

void pipeline_step(uint16_t sr_inputs, uint16_t spare_buttons, const uint16_t *analog, uint16_t now)
{
	for (uint8_t i = 0; i < HSR_SR_INPUTS; i++) bit_put(raw_bits, HSR_PHYS_SR_FIRST + i, (sr_inputs >> i) & 1);
	for (uint8_t i = 0; i < HSR_SPARE_PINS; i++) bit_put(raw_bits, HSR_PHYS_SPARE_FIRST + i, (spare_buttons >> i) & 1);
	uint8_t a2b_end = a2b_get(scaled_axis_data);

	encoders_process(now);
	buttons_debounce(now, a2b_end);
	buttons_logical(now);
	axes_process(analog, now);
	leds_process(now);
}

uint8_t pipeline_report(const JoyLayout *L, uint8_t *out)
{
	uint8_t buttons[HSR_MAX_BUTTONS / 8];
	uint8_t povs[HSR_MAX_POVS];
	buttons_get(buttons, NULL, NULL, povs, NULL);

	uint8_t pos = (L->buttons + 7) / 8;
	memcpy(out, buttons, pos);
	for (uint8_t i = 0; i < L->axes; i++)
	{
		analog_data_t v = axis_out(L->axis_index[i]);
		out[pos++] = (uint8_t)v;
		out[pos++] = (uint8_t)((uint16_t)v >> 8);
	}
	for (uint8_t i = 0; i < L->povs; i++) out[pos++] = povs[i];
	return pos;
}

void pipeline_params(params_report_t *p, const uint16_t *analog)
{
	pipeline_params_parts((uint8_t *)p, (uint8_t *)p + PIPELINE_PARAMS_HEAD, analog);
}

// Field by field at the struct's offsets (the AVR and the PC are both little-endian).
#define HEAD(f)  (head + offsetof(params_report_t, f))
#define TAIL(f)  (tail + offsetof(params_report_t, f) - PIPELINE_PARAMS_HEAD)

void pipeline_params_parts(uint8_t *head, uint8_t *tail, const uint16_t *analog)
{
	const uint16_t version = HSR_FIRMWARE_VERSION;
	memcpy(HEAD(firmware_version), &version, sizeof(version));
	memcpy(HEAD(raw_axis_data), raw_axis_data, sizeof(raw_axis_data));
	for (uint8_t i = 0; i < HSR_MAX_AXES; i++)
	{
		analog_data_t v = axis_out(i);
		memcpy(HEAD(axis_data) + i * sizeof(v), &v, sizeof(v));
	}
	memcpy(HEAD(analog_inputs), analog, 9 * sizeof(uint16_t));
	memcpy(TAIL(analog_inputs_a2a3), analog + 9, 2 * sizeof(uint16_t));
	buttons_get(NULL, TAIL(log_button_data), HEAD(phy_button_data), NULL, TAIL(shift_button_data));
}

#undef HEAD
#undef TAIL

// The pieces' fields must fall on the right side of the split.
HSR_STATIC_ASSERT(offsetof(params_report_t, phy_button_data) + HSR_MAX_PHYS / 8 <= PIPELINE_PARAMS_HEAD, "params head");
HSR_STATIC_ASSERT(offsetof(params_report_t, analog_inputs) + 9 * 2 <= PIPELINE_PARAMS_HEAD, "params head");
HSR_STATIC_ASSERT(offsetof(params_report_t, shift_button_data) >= PIPELINE_PARAMS_HEAD, "params tail");
HSR_STATIC_ASSERT(offsetof(params_report_t, analog_inputs_a2a3) >= PIPELINE_PARAMS_HEAD, "params tail");
