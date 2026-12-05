// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The spectrum sweep's engine (radio_spectrum.h). Its state is static, in normal RAM: the radio core's own struct sits
// in the CPU-only RAM, which has no room for the bins
#include <string.h>
#include "radio/radio_spectrum.h"

// Only the compiler may reorder around the sequence count: the reader is a task the radio task can preempt, on the
// same core, so a memory barrier is not needed
#define ORDER()	__asm__ __volatile__("" ::: "memory")

static struct {
	volatile uint16_t seq;		// odd while the radio task writes what the view shows
	uint8_t state, refused;
	uint16_t sweeps;
	uint16_t point;			// the next point of the plan
	spectrum_plan_t plan;
	uint8_t shown[SPECTRUM_BINS_MAX];	// the last complete sweep
	uint8_t work[SPECTRUM_BINS_MAX];	// the sweep being measured
} e;

static void write_begin(void)
{
	e.seq++;
	ORDER();
}

static void write_end(void)
{
	ORDER();
	e.seq++;
}

void spectrum_engine_reset(void)
{
	write_begin();
	uint16_t seq = e.seq;
	memset((void *)&e, 0, sizeof(e));
	e.seq = seq;
	write_end();
}

bool spectrum_engine_begin(uint32_t center_hz, uint8_t span, uint8_t bins, uint32_t band_lo_hz, uint32_t band_hi_hz)
{
	spectrum_plan_t p;
	if (!spectrum_plan_make(&p, center_hz, (spectrum_span_t)span, bins, band_lo_hz, band_hi_hz)) {
		return false;
	}
	write_begin();
	e.plan = p;
	e.point = 0;
	e.sweeps = 0;
	memset(e.shown, 0, sizeof(e.shown));
	memset(e.work, 0, sizeof(e.work));
	write_end();
	return true;
}

uint32_t spectrum_engine_hz(void)
{
	return spectrum_point_hz(&e.plan, e.point);
}

bool spectrum_engine_level(int16_t dbm)
{
	if (e.plan.points == 0) {
		return false;
	}
	uint8_t b = spectrum_dbm_to_byte(dbm);
	uint8_t bin = spectrum_point_bin(&e.plan, e.point);
	if (b > e.work[bin]) {
		e.work[bin] = b;
	}
	if (++e.point < e.plan.points) {
		return false;
	}
	write_begin();
	memcpy(e.shown, e.work, sizeof(e.shown));
	e.sweeps++;
	write_end();
	memset(e.work, 0, sizeof(e.work));
	e.point = 0;
	return true;
}

void spectrum_engine_set_state(uint8_t state, uint8_t refused)
{
	write_begin();
	e.state = state;
	e.refused = refused;
	write_end();
}

uint8_t spectrum_engine_state(void)
{
	return e.state;
}

void spectrum_engine_view(radio_spectrum_view_t *out)
{
	uint16_t seq;
	do {
		seq = e.seq;
		ORDER();
		memset(out, 0, sizeof(*out));
		out->state = e.state;
		out->refused = e.refused;
		out->sweeps = e.sweeps;
		out->plan = e.plan;
		memcpy(out->bins, e.shown, sizeof(out->bins));
		ORDER();
	} while ((seq & 1u) != 0 || seq != e.seq);
}
