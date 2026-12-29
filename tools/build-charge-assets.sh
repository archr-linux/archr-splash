#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#
# Renders assets/charge.svg (the charging screen's art) at every art size
# archr-charge picks from (about 2/3 of the panel's shorter side) into
# assets/charge-<size>.chg.
#
#   tools/build-charge-assets.sh FONT    (FONT: Inter-SemiBold.ttf; needs
#                                         rsvg-convert, python3 with numpy,
#                                         pillow and zstandard)
#
# 213: 480x320; 320: 640x480, 854x480; 360: 960x544; 400: 1024x600;
# 480: 720x720, 1280x720; 512: 1024x768; 720: 1920x1080; 160, 240: small.
set -e
font=${1:?usage: $0 Inter-SemiBold.ttf}
cd "$(dirname "$0")/.."
for s in 160 213 240 320 360 400 480 512 720; do
	${PYTHON:-python3} tools/encode_charge.py assets/charge.svg "$font" "$s" "assets/charge-$s.chg" &
done
wait
