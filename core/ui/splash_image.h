// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Diego Guevara
// A boot screen image of the owner's choice, in place of the drawn mark and wordmark. Present only when
// config/splash/splash_image_data.h is (tools/splash_image.py writes it from config/splash/boot.png): without it
// SPLASH_IMAGE is 0 and the stock boot screen is drawn. Header-only and included by ui_screens.c alone, so it adds no
// source to any build list. After adding or deleting the data header, rebuild from clean (make clean): dependency
// files only track headers a build found.
#ifndef UI_SPLASH_IMAGE_H
#define UI_SPLASH_IMAGE_H

// SPLASH_IMAGE_DATA names another data header (a quoted path): the host tests render a sample with it
#if !defined(SPLASH_IMAGE_DATA) && __has_include("../../config/splash/splash_image_data.h")
#define SPLASH_IMAGE_DATA	"../../config/splash/splash_image_data.h"
#endif

#ifdef SPLASH_IMAGE_DATA
#include <stdint.h>
#include <stdbool.h>
#include "gfx.h"
#include "ui_screens.h"
#include "fmt.h"
#include SPLASH_IMAGE_DATA
#define SPLASH_IMAGE		1

// The next 4-bit code of the packed pixels, the high half of a byte first
static uint8_t splash_image_code(uint32_t *at)
{
	uint8_t b = *at / 2u < sizeof splash_image_pixels ? splash_image_pixels[*at / 2u] : 0;
	return (*at)++ & 1u ? (b & 0x0Fu) : (uint8_t)(b >> 4);
}

// The packed image (the codes: pack in tools/splash_image.py)
static void splash_image_pixels_draw(int img_x, int img_y)
{
	const uint32_t shorts = 14u - SPLASH_IMAGE_COLORS;
	uint32_t at = 0, run = 0;
	uint8_t color = SPLASH_IMAGE_COLORS;	// that value: clear
	for (int y = 0; y < (int)SPLASH_IMAGE_H; y++) {
		for (int x = 0; x < (int)SPLASH_IMAGE_W; x++) {
			if (run > 0) {
				run--;
			} else {
				uint8_t c = splash_image_code(&at);
				if (c <= SPLASH_IMAGE_COLORS) {
					color = c;
				} else if (c < 15u) {
					run = c - SPLASH_IMAGE_COLORS - 1u;
				} else {
					run = shorts + splash_image_code(&at);
					if (run == shorts + 15u) {
						run += (uint32_t)splash_image_code(&at) << 4;
						run += splash_image_code(&at);
					}
				}
			}
			if (color < SPLASH_IMAGE_COLORS)
				gfx_pixel(img_x + x, img_y + y, splash_image_palette[color]);
		}
	}
}

// The boot screen with the image: the image, the owner's two lines, then board and version along the bottom, stacked
// and centered as the stock screen does. An image too tall for the text below it (a full-screen one) is centered on
// the screen and the text goes over its lower part on a background band. False when the image can't be shown on this
// panel (larger than it, or 1 bpp): the stock screen is drawn instead
static bool splash_image_draw(const char *board_name, const char *version, const char *line1, const char *line2)
{
	int w = gfx_width(), h = gfx_height();
	if (gfx_bpp() == 1 || (int)SPLASH_IMAGE_W > w || (int)SPLASH_IMAGE_H > h)
		return false;
	const ui_layout_t *L = &ui_layout;
	gfx_clear(ui_col.bg);

	const char *lines[2] = { line1 != NULL ? line1 : "", line2 != NULL ? line2 : "" };
	int n_lines = (lines[0][0] != '\0') + (lines[1][0] != '\0');
	const font_t *lf = L->medium;
	for (int i = 0; i < 2; i++)
		if (gfx_text_width(lf, lines[i]) > w - 2)
			lf = L->small;

	// Footer: board and version; too wide, one space between them, then the version alone (as ui_draw_splash)
	const font_t *ff = L->tiny;
	char foot[48];
	static const char *const seps[] = { "  ", " ", NULL };
	for (int i = 0; i < 3; i++) {
		sbuf_t b;
		sb_init(&b, foot, sizeof foot);
		if (seps[i] != NULL) {
			sb_str(&b, board_name);
			sb_str(&b, seps[i]);
		}
		sb_str(&b, version);
		if (gfx_text_width(ff, foot) <= w)
			break;
	}
	int foot_y = h - ff->h;
	int gap = h >= 200 ? 8 : h >= 100 ? 4 : 2;
	int text_h = n_lines > 0 ? gap + n_lines * lf->h : 0;

	int img_y, text_y;
	int total = (int)SPLASH_IMAGE_H + text_h;
	if (total <= foot_y - gap) {
		img_y = (foot_y - gap - total) / 2;
		text_y = img_y + (int)SPLASH_IMAGE_H + (n_lines > 0 ? gap : 0);
	} else {
		img_y = (h - (int)SPLASH_IMAGE_H) / 2;
		text_y = foot_y - n_lines * lf->h;
	}
	splash_image_pixels_draw((w - (int)SPLASH_IMAGE_W) / 2, img_y);

	// Over the image (full screen): a band of the background keeps the text readable
	if (text_y + n_lines * lf->h > img_y + (int)SPLASH_IMAGE_H || foot_y < img_y + (int)SPLASH_IMAGE_H) {
		int band_y = n_lines > 0 && text_y < foot_y ? text_y : foot_y;
		gfx_fill(0, band_y, w, h - band_y, ui_col.bg);
	}
	for (int i = 0; i < 2; i++) {
		if (lines[i][0] == '\0')
			continue;
		gfx_text(lf, (w - gfx_text_width(lf, lines[i])) / 2, text_y, lines[i], ui_col.fg);
		text_y += lf->h;
	}
	gfx_text(ff, (w - gfx_text_width(ff, foot)) / 2, foot_y, foot, ui_col.dim);
	return true;
}
#else
#define SPLASH_IMAGE		0
#endif

#endif
