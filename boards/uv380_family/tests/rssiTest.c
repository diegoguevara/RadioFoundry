// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The AT1846S level scale (uvf_rssi.h): one conversion for the status poll and the spectrum sweep, with the field
// calibration's numbers (hardware-dm1701.md 5.9)
#include <stdio.h>
#include "uvf_rssi.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
	CHECK(uvf_rssi_dbm(50, true) == -101);
	CHECK(uvf_rssi_dbm(0, true) == -151);
	CHECK(uvf_rssi_dbm(255, true) == 104);
	CHECK(uvf_rssi_dbm(50, false) == -105);
	CHECK(uvf_rssi_dbm(0, false) == -164);
	CHECK(uvf_rssi_dbm(27, false) == -132);
	if (failures) {
		printf("rssiTest: %d failures\n", failures);
		return 1;
	}
	printf("rssiTest: all passed\n");
	return 0;
}
