// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The spectrum sweep's plan (docs/spec/spectrum.md): which frequencies a sweep measures and which bin each lands in,
// and the level byte the bins hold. Pure arithmetic: no board, no RTOS
#ifndef SPECTRUM_PLAN_H
#define SPECTRUM_PLAN_H

#include <stdint.h>
#include <stdbool.h>

// The receiver's narrowest channel: every channel in a span is measured on this raster (no channel unmeasured)
#define SPECTRUM_RASTER_HZ	12500u
// The most bins a sweep holds: the widest graph, one bin a pixel
#define SPECTRUM_BINS_MAX	160u
// spectrum_byte_to_dbm of a bin not measured yet, and the floor of a sweep with none
#define SPECTRUM_DBM_NONE	INT16_MIN

// The spans, each side of the center
typedef enum {
	SPECTRUM_SPAN_100K, SPECTRUM_SPAN_250K, SPECTRUM_SPAN_500K, SPECTRUM_SPAN_1M, SPECTRUM_SPAN_2M5, SPECTRUM_SPAN_5M,
	SPECTRUM_SPAN_COUNT
} spectrum_span_t;

// A sweep's points: lo_hz, lo_hz + step_hz, ... (points of them), spread over bins. Wide spans step by the raster
// and a bin shows the strongest of its points; a span narrower than the bins measures one point a bin, at its center
typedef struct {
	uint32_t lo_hz;
	uint32_t step_hz;
	uint16_t points;
	uint8_t bins;
	uint8_t span;		// spectrum_span_t
} spectrum_plan_t;

// Half the span (each side of the center); 0 for an unknown span
uint32_t spectrum_span_half_hz(spectrum_span_t s);
// The plan around center_hz, shifted to lie inside [band_lo_hz, band_hi_hz] with its full width. False: the band is
// narrower than the span, or bins is 0 or over SPECTRUM_BINS_MAX, or the span is unknown; the plan is then left empty
// (no points), and the helpers below answer 0 for it
bool spectrum_plan_make(spectrum_plan_t *p, uint32_t center_hz, spectrum_span_t s, uint8_t bins, uint32_t band_lo_hz,
	uint32_t band_hi_hz);
uint32_t spectrum_point_hz(const spectrum_plan_t *p, uint16_t i);
// The bin a point lands in: points spread evenly, each bin 1 or more of them
uint8_t spectrum_point_bin(const spectrum_plan_t *p, uint16_t i);
// The middle of a bin's points
uint32_t spectrum_bin_hz(const spectrum_plan_t *p, uint8_t bin);

// A bin's level in one byte: dBm + 160, 1..255 (-159..+95 dBm, clamped); 0 = not measured yet
uint8_t spectrum_dbm_to_byte(int16_t dbm);
int16_t spectrum_byte_to_dbm(uint8_t b);
// The strongest bin (the first of equals); 0 when none is measured
uint8_t spectrum_peak_bin(const uint8_t *bins, uint8_t n);
// The noise floor: the 20th percentile of the measured bins, so a few strong signals don't lift it
int16_t spectrum_floor_dbm(const uint8_t *bins, uint8_t n);

#endif
