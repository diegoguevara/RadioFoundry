// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The spectrum sweep's plan (core/radio/spectrum_plan.c): the raster, points to bins, narrow spans, the band edge,
// the level byte, the peak and the floor
#include <stdio.h>
#include <string.h>
#include "radio/spectrum_plan.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

#define BAND_LO	400000000u
#define BAND_HI	480000000u

// Points per bin over the whole plan
static void count_bins(const spectrum_plan_t *p, uint8_t *per_bin)
{
	memset(per_bin, 0, SPECTRUM_BINS_MAX);
	for (uint16_t i = 0; i < p->points; i++) {
		uint8_t b = spectrum_point_bin(p, i);
		if (b < p->bins) {
			per_bin[b]++;
		}
	}
}

static void test_plan_1m_160(void)
{
	spectrum_plan_t p;
	CHECK(spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_1M, 160, BAND_LO, BAND_HI));
	CHECK(p.points == 160);
	CHECK(p.step_hz == SPECTRUM_RASTER_HZ);
	CHECK(p.lo_hz == 430006250u);
	CHECK(p.bins == 160);
	CHECK(spectrum_point_bin(&p, 0) == 0);
	CHECK(spectrum_point_bin(&p, 159) == 159);
	CHECK(spectrum_point_hz(&p, 159) == 431993750u);
	CHECK(spectrum_bin_hz(&p, 80) == 431006250u);
}

static void test_plan_5m_complete(void)
{
	spectrum_plan_t p;
	uint8_t per_bin[SPECTRUM_BINS_MAX];
	CHECK(spectrum_plan_make(&p, 440000000u, SPECTRUM_SPAN_5M, 160, BAND_LO, BAND_HI));
	CHECK(p.points == 800);
	CHECK(p.step_hz == SPECTRUM_RASTER_HZ);
	count_bins(&p, per_bin);
	for (unsigned b = 0; b < 160; b++) {
		CHECK(per_bin[b] == 5);
	}
	// A bin's frequency is the middle of its points
	CHECK(spectrum_bin_hz(&p, 0) == spectrum_point_hz(&p, 2));
}

static void test_plan_narrow(void)
{
	spectrum_plan_t p;
	CHECK(spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_100K, 160, BAND_LO, BAND_HI));
	CHECK(p.points == 160);
	CHECK(p.step_hz == 1250);
	CHECK(spectrum_bin_hz(&p, 0) == 431000000u - 100000u + 625u);
	CHECK(spectrum_point_bin(&p, 37) == 37);
}

static void test_plan_128_bins(void)
{
	spectrum_plan_t p;
	uint8_t per_bin[SPECTRUM_BINS_MAX];
	CHECK(spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_1M, 128, BAND_LO, BAND_HI));
	CHECK(p.points == 160);
	count_bins(&p, per_bin);
	for (uint16_t i = 0; i < p.points; i++) {
		CHECK(spectrum_point_bin(&p, i) < 128);
	}
	for (unsigned b = 0; b < 128; b++) {
		CHECK(per_bin[b] == 1 || per_bin[b] == 2);
	}
}

static void test_plan_band_edge(void)
{
	spectrum_plan_t p;
	CHECK(spectrum_plan_make(&p, 400200000u, SPECTRUM_SPAN_1M, 160, BAND_LO, BAND_HI));
	CHECK(p.lo_hz >= BAND_LO);
	CHECK(spectrum_point_hz(&p, (uint16_t)(p.points - 1u)) <= BAND_HI);
	CHECK(p.points == 160);		// the full width, shifted inside the band
	CHECK(p.lo_hz == 400006250u);
	CHECK(spectrum_plan_make(&p, 479900000u, SPECTRUM_SPAN_1M, 160, BAND_LO, BAND_HI));
	CHECK(spectrum_point_hz(&p, (uint16_t)(p.points - 1u)) <= BAND_HI);
	CHECK(p.lo_hz == 478006250u);
	// A band narrower than the span can't hold it
	CHECK(!spectrum_plan_make(&p, 400500000u, SPECTRUM_SPAN_1M, 160, 400000000u, 401000000u));
	// Nor can a bin count of 0 or over the maximum
	CHECK(!spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_1M, 0, BAND_LO, BAND_HI));
	CHECK(!spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_1M, 161, BAND_LO, BAND_HI));
	CHECK(!spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_COUNT, 160, BAND_LO, BAND_HI));
}

// A refused plan is left empty, and the helpers stay safe on it (no division by zero)
static void test_plan_refused_is_empty(void)
{
	spectrum_plan_t p;
	memset(&p, 0xA5, sizeof p);
	CHECK(!spectrum_plan_make(&p, 431000000u, SPECTRUM_SPAN_1M, 0, BAND_LO, BAND_HI));
	CHECK(p.points == 0 && p.bins == 0 && p.step_hz == 0 && p.lo_hz == 0);
	CHECK(spectrum_point_bin(&p, 5) == 0);
	CHECK(spectrum_bin_hz(&p, 5) == 0);
	CHECK(spectrum_point_hz(&p, 5) == 0);
	uint8_t none[1] = { 0 };
	CHECK(spectrum_peak_bin(none, 0) == 0);
}

static void test_spans(void)
{
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_100K) == 100000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_250K) == 250000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_500K) == 500000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_1M) == 1000000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_2M5) == 2500000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_5M) == 5000000u);
	CHECK(spectrum_span_half_hz(SPECTRUM_SPAN_COUNT) == 0u);
}

static void test_dbm_byte(void)
{
	CHECK(spectrum_dbm_to_byte(-160) == 1);
	CHECK(spectrum_dbm_to_byte(-200) == 1);
	CHECK(spectrum_dbm_to_byte(-97) == 63);
	CHECK(spectrum_dbm_to_byte(200) == 255);
	for (int16_t d = -120; d <= -20; d++) {
		CHECK(spectrum_byte_to_dbm(spectrum_dbm_to_byte(d)) == d);
	}
	CHECK(spectrum_byte_to_dbm(0) == SPECTRUM_DBM_NONE);
}

static void test_peak_floor(void)
{
	uint8_t bins[160];
	for (unsigned i = 0; i < 160; i++) {
		bins[i] = spectrum_dbm_to_byte((int16_t)(i & 1 ? -120 : -119));
	}
	bins[42] = spectrum_dbm_to_byte(-60);
	bins[90] = spectrum_dbm_to_byte(-60);	// equal: the first wins
	bins[10] = 0;				// not measured yet: ignored
	CHECK(spectrum_peak_bin(bins, 160) == 42);
	int16_t floor = spectrum_floor_dbm(bins, 160);
	CHECK(floor >= -120 && floor <= -119);
	memset(bins, 0, sizeof bins);
	CHECK(spectrum_floor_dbm(bins, 160) == SPECTRUM_DBM_NONE);
	CHECK(spectrum_peak_bin(bins, 160) == 0);
}

int main(void)
{
	test_plan_1m_160();
	test_plan_5m_complete();
	test_plan_narrow();
	test_plan_128_bins();
	test_plan_band_edge();
	test_plan_refused_is_empty();
	test_spans();
	test_dbm_byte();
	test_peak_floor();
	if (failures) {
		printf("spectrumPlanTest: %d failures\n", failures);
		return 1;
	}
	printf("spectrumPlanTest: all passed\n");
	return 0;
}
