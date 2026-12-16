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
	// Listening: what the view shows, then the automatic check's own
	uint32_t listen_hz;
	uint8_t listen_mode, heard;	// spectrum_listen_mode_t, spectrum_heard_t
	int16_t live_dbm;
	bool fm;			// automatic: this frequency was found FM (the FM memory)
	bool dmr_seen;			// automatic: DMR sync heard here since the listen began
	bool checking;			// automatic: a carrier with no sync since check_ms
	uint32_t check_ms;
	uint32_t carrier_ms;		// the last carrier or sync heard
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
	if (state != SPECTRUM_LISTEN) {
		e.heard = SPECTRUM_HEARD_NONE;	// valid while listening only; listen_hz stays, the last one listened to
		e.live_dbm = 0;
		e.checking = false;
	}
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
		out->listen_hz = e.listen_hz;
		out->listen_mode = e.listen_mode;
		out->heard = e.heard;
		out->live_dbm = e.live_dbm;
		ORDER();
	} while ((seq & 1u) != 0 || seq != e.seq);
}

uint8_t spectrum_listen_begin(uint32_t hz, uint8_t mode, bool dmr, uint32_t now_ms)
{
	if (!dmr || mode > SPECTRUM_LISTEN_DMR) {
		mode = SPECTRUM_LISTEN_FM;
	}
	// The FM memory belongs to one frequency, heard automatically, and lapses with the quiet
	bool keep = e.fm && hz == e.listen_hz && mode == SPECTRUM_LISTEN_AUTO && now_ms - e.carrier_ms < SPECTRUM_FM_QUIET_MS;
	write_begin();
	e.state = SPECTRUM_LISTEN;
	e.refused = SPECTRUM_REFUSE_NONE;
	e.listen_hz = hz;
	e.listen_mode = mode;
	e.live_dbm = 0;
	e.fm = keep;
	e.dmr_seen = e.checking = false;
	e.heard = mode == SPECTRUM_LISTEN_FM || keep ? SPECTRUM_HEARD_FM :
		  mode == SPECTRUM_LISTEN_DMR ? SPECTRUM_HEARD_DMR : SPECTRUM_HEARD_NONE;
	write_end();
	return e.heard == SPECTRUM_HEARD_FM ? RADIO_MODE_FM : RADIO_MODE_DMR;
}

bool spectrum_listen_poll(uint32_t now_ms, bool carrier, bool sync, int16_t dbm, uint8_t *mode)
{
	bool retune = false;
	uint8_t heard = e.heard;
	if (carrier || sync) {
		e.carrier_ms = now_ms;
	}
	if (e.listen_mode != SPECTRUM_LISTEN_AUTO) {
		// Forced: no check, no memory
	} else if (e.fm) {
		if (!carrier && now_ms - e.carrier_ms >= SPECTRUM_FM_QUIET_MS) {
			e.fm = false;		// quiet long enough for another station: check the next carrier again
			heard = SPECTRUM_HEARD_NONE;
			*mode = RADIO_MODE_DMR;
			retune = true;
		}
	} else if (sync) {
		e.dmr_seen = true;
		e.checking = false;
		heard = SPECTRUM_HEARD_DMR;
	} else if (carrier || (e.checking && now_ms - e.carrier_ms < SPECTRUM_CARRIER_HOLD_MS)) {
		if (!e.checking) {
			e.checking = true;
			e.check_ms = now_ms;
			heard = SPECTRUM_HEARD_CHECKING;
		} else if (now_ms - e.check_ms >= SPECTRUM_DMR_CHECK_MS) {
			e.fm = true;		// a carrier with no DMR sync for the whole window
			e.checking = false;
			heard = SPECTRUM_HEARD_FM;
			*mode = RADIO_MODE_FM;
			retune = true;
		}
	} else if (e.checking) {
		e.checking = false;	// gone before the check decided
		heard = e.dmr_seen ? SPECTRUM_HEARD_DMR : SPECTRUM_HEARD_NONE;
	}
	if (heard != e.heard || dbm != e.live_dbm) {
		write_begin();
		e.heard = heard;
		e.live_dbm = dbm;
		write_end();
	}
	return retune;
}
