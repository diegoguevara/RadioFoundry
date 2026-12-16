// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The AT1846S signal level (register 0x1B's high byte) in dBm: the field calibration's constants per band
// (hardware-dm1701.md 5.9). One conversion for the status poll and the spectrum sweep
#ifndef UVF_RSSI_H
#define UVF_RSSI_H

#include <stdint.h>
#include <stdbool.h>

static inline int16_t uvf_rssi_dbm(uint8_t raw, bool uhf)
{
	return uhf ? (int16_t)(raw - 151) : (int16_t)(-164 + raw * 32 / 27);
}

#endif
