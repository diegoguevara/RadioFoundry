<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Diego Guevara -->

# Boot screen image

A PNG of your own in place of the drawn RadioFoundry mark and name on the boot screen. The board and version line
stays below it; the codeplug's two boot text lines are left out (see below).

| File | What it is |
|---|---|
| `boot.png` | Your image. Any size: it is scaled down to fit |
| `splash_image_data.h` | The image as C data, written by `tools/splash_image.py`. Committed, so a build needs no Pillow |

## The current image

The HK3DG badge on black. `preview.png` shows it on a 160x128 boot screen with the boot text lines empty. It was
converted with:

```
python3 tools/splash_image.py --max 160x114 --colors 13 --keep "#F07808,#FCD700,#14288A,#D70A19"
```

`--max 160x114` leaves the bottom rows to the board and version line. `--keep` holds the orange of the bolts and the
flag's yellow, blue and red, which the reduction to 13 colors would otherwise turn gray.

With an image, the boot screen leaves out the codeplug's two boot text lines (Boot 1 and Boot 2): the badge has the
callsign and DMR ID, and the lines would cover its lower part. `core/ui/ui.c` blanks them only at startup, so the USB
loader's banner and the backlight test, which draw the same screen with lines of their own, still show those lines.

## Change the image

```
python3 tools/splash_image.py                          # config/splash/boot.png -> splash_image_data.h
python3 tools/splash_image.py --preview /tmp/boot.png  # also writes the result as the radio will show it
make clean BOARD=mduv380 && make BOARD=mduv380 VARIANT=diego
```

Rebuild from clean after adding or deleting `splash_image_data.h`: dependency files only track headers a build found.
To go back to the stock boot screen, delete `splash_image_data.h`.

| Option | Default | Use |
|---|---|---|
| `--max WxH` | `160x128` | The largest size. Smaller than the screen leaves room for the text lines below the image |
| `--colors N` | 12 | Colors, 2 to 13. The screen shows 16 at once; the background, text and footer take the rest |
| `--dither` | off | Floyd-Steinberg dithering, for photos. Flat artwork looks cleaner without it |
| `--keep #RRGGBB,...` | none | Colors always in the palette: small accents the reduction would drop |

## Layout

The image, the two text lines and the footer are stacked and centered. An image too tall for that (a full-screen
160x128 one) is centered on the screen, and the text lines and footer go over its lower part on a dark band.

Size on flash: runs of one color are packed, with no loss. The current image takes 3.7 KB (6.1 KB at half a byte a
pixel). Flat artwork packs well, a dithered photo hardly at all.

## Preview without a radio

`make -C tests/host ui-gallery` renders `docs/ux/screens/160x128/boot.png` with the image. Don't commit the gallery
PNGs it changes (`git checkout docs/ux/screens`).

The drawing code is `core/ui/splash_image.h`; `ui_draw_splash` in `core/ui/ui_screens.c` calls it.
