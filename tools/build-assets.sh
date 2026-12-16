#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#
# Renders assets/new_boot.svg at every art width of main.c (ART_WIDTHS) and
# encodes assets/archeros-<width>.anim (dithered: the background is a radial
# gradient that bands in RGB565).
#
#   tools/build-assets.sh [WORKDIR]     (needs what render-frames.mjs needs,
#                                        python3 with zstandard and pillow)
set -e
cd "$(dirname "$0")/.."
work=${1:-$(mktemp -d)}
for w in 480 640 720 1024; do
	node tools/render-frames.mjs assets/new_boot.svg "$w" "$work/$w"
	${PYTHON:-python3} tools/encode_anim.py "$work/$w" "assets/archeros-$w.anim" --dither &
done
wait
