// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The spectrum sweep's plan (spectrum_plan.h)
#include <string.h>
#include "spectrum_plan.h"

#define BYTE_OFFSET_DBM	160

uint32_t spectrum_span_half_hz(spectrum_span_t s)
{
	static const uint32_t half[SPECTRUM_SPAN_COUNT] = { 100000u, 250000u, 500000u, 1000000u, 2500000u, 5000000u };
	return (unsigned)s < SPECTRUM_SPAN_COUNT ? half[s] : 0u;
}

bool spectrum_plan_make(spectrum_plan_t *p, uint32_t center_hz, spectrum_span_t s, uint8_t bins, uint32_t band_lo_hz,
	uint32_t band_hi_hz)
{
	memset(p, 0, sizeof(*p));	// refused: an empty plan, which the helpers below answer with 0
	uint32_t half = spectrum_span_half_hz(s);
	if (half == 0u || bins == 0u || bins > SPECTRUM_BINS_MAX || band_hi_hz < band_lo_hz ||
	    band_hi_hz - band_lo_hz < 2u * half) {
		return false;
	}
	// Whole span inside the band: the window moves, its width doesn't (a band edge is not crossed)
	if (center_hz < band_lo_hz + half) {
		center_hz = band_lo_hz + half;
	} else if (center_hz > band_hi_hz - half) {
		center_hz = band_hi_hz - half;
	}
	uint32_t raster_points = 2u * half / SPECTRUM_RASTER_HZ;
	if (raster_points >= bins) {
		p->step_hz = SPECTRUM_RASTER_HZ;
		p->points = (uint16_t)raster_points;
	} else {
		p->step_hz = 2u * half / bins;
		p->points = bins;
	}
	p->lo_hz = center_hz - half + p->step_hz / 2u;
	p->bins = bins;
	p->span = (uint8_t)s;
	return true;
}

uint32_t spectrum_point_hz(const spectrum_plan_t *p, uint16_t i)
{
	return p->lo_hz + (uint32_t)i * p->step_hz;
}

uint8_t spectrum_point_bin(const spectrum_plan_t *p, uint16_t i)
{
	if (p->points == 0u) {
		return 0;
	}
	return (uint8_t)((uint32_t)i * p->bins / p->points);
}

uint32_t spectrum_bin_hz(const spectrum_plan_t *p, uint8_t bin)
{
	if (p->bins == 0u) {
		return 0;
	}
	// The points i with i * bins / points == bin: from ceil(bin * points / bins) to ceil((bin + 1) * points / bins) - 1
	uint32_t first = ((uint32_t)bin * p->points + p->bins - 1u) / p->bins;
	uint32_t last = (((uint32_t)bin + 1u) * p->points + p->bins - 1u) / p->bins - 1u;
	return p->lo_hz + (first + last) * p->step_hz / 2u;
}

uint8_t spectrum_dbm_to_byte(int16_t dbm)
{
	int32_t b = (int32_t)dbm + BYTE_OFFSET_DBM;
	return (uint8_t)(b < 1 ? 1 : b > 255 ? 255 : b);
}

int16_t spectrum_byte_to_dbm(uint8_t b)
{
	return b == 0u ? SPECTRUM_DBM_NONE : (int16_t)(b - BYTE_OFFSET_DBM);
}

uint8_t spectrum_peak_bin(const uint8_t *bins, uint8_t n)
{
	uint8_t best = 0;
	for (uint8_t i = 1; i < n; i++) {
		if (bins[i] > bins[best]) {
			best = i;
		}
	}
	return best;
}

int16_t spectrum_floor_dbm(const uint8_t *bins, uint8_t n)
{
	// A histogram of the bytes, no sort: at most 160 bins
	uint8_t count[256] = { 0 };
	uint16_t measured = 0;
	for (uint8_t i = 0; i < n; i++) {
		if (bins[i] != 0u) {
			count[bins[i]]++;
			measured++;
		}
	}
	if (measured == 0u) {
		return SPECTRUM_DBM_NONE;
	}
	uint16_t want = (uint16_t)((measured + 4u) / 5u), seen = 0;
	for (unsigned b = 1; b < 256u; b++) {
		seen += count[b];
		if (seen >= want) {
			return spectrum_byte_to_dbm((uint8_t)b);
		}
	}
	return SPECTRUM_DBM_NONE;
}
