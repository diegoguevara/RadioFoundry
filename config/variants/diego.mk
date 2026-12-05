# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Diego Guevara
## title: Diego
## summary: Personal build for my TYT MD-UV390 and Radioddity DB25-D PRO. Amateur use.
##
## A personal variant (make VARIANT=diego), kept in my fork only. It lives in its own file so upstream merges never
## conflict with it. Build:
##   make BOARD=mduv380 VARIANT=diego              # MD-UV390 (5 W)
##   make BOARD=mduv380 VARIANT=diego POWER=10w    # MD-UV390 Plus 10 W
##   make BOARD=db25d   VARIANT=diego              # DB25-D PRO
## Check what it resolves to: make BOARD=<board> VARIANT=diego print-config

# Start from upstream's amateur list (no encryption, no dispatch/fleet features), so its changes reach this build.
include config/variants/amateur.mk

# My own choices go below. Each `?=` sets a switch before the board's and the global defaults, so it wins over them;
# the make command line still wins over this file. Uncomment what you want.

# Menus in Spanish by default (Spanish is built in; this only picks the default language)
# CONFIG_LANG_DEFAULT_ES ?= y

# Leave out what I don't use to save flash
# CONFIG_DMR_TRUNK ?= n
# CONFIG_SNMP ?= n
