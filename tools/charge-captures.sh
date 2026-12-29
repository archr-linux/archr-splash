#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#
# The charging screen as archr-charge draws it (tests/charge_render: the
# same size pick, layout and compose), as PNG, for comparing with the
# approved mock-up:
#
#   tools/charge-captures.sh OUTDIR [MOCKDIR]   (needs cc, libzstd, magick)
#
# <w>x<h>-<percent>-<a|b>.png: a is the stage shown, b the stage it blinks
# to (100 % is steady: a only). With MOCKDIR (r36-a.png ... rg-full.png of
# the mock-up) it also prints how many pixels differ and by how much.
set -e
out=${1:?usage: $0 OUTDIR [MOCKDIR]}
mock=$2
cd "$(dirname "$0")/.."
make -s charge-render
mkdir -p "$out"
shot() { # w h percent phase
	tests/charge_render assets "$1" "$2" "$3" 0 "$4" "$out/tmp.ppm" >/dev/null
	ab=a; [ "$4" = 1 ] && ab=b
	magick "$out/tmp.ppm" "$out/$1x$2-$3-$ab.png"
	rm -f "$out/tmp.ppm"
}
for r in "640 480" "1024 768"; do
	set -- $r
	shot "$1" "$2" 47 0; shot "$1" "$2" 47 1
	shot "$1" "$2" 8 0; shot "$1" "$2" 8 1
	shot "$1" "$2" 100 0
done
for r in "480 320" "720 720" "1280 720" "1024 600"; do
	set -- $r
	shot "$1" "$2" 47 0; shot "$1" "$2" 47 1
done
if [ -n "$mock" ]; then
	for p in r36-a:640x480-47-a r36-b:640x480-47-b r36-low-a:640x480-8-a \
		r36-low-b:640x480-8-b r36-full:640x480-100-a rg-a:1024x768-47-a \
		rg-b:1024x768-47-b rg-full:1024x768-100-a; do
		m=${p%%:*} c=${p#*:}
		ae=$(magick compare -metric AE "$mock/$m.png" "$out/$c.png" null: 2>&1 || :)
		fuzz=$(magick compare -metric AE -fuzz 10% "$mock/$m.png" "$out/$c.png" null: 2>&1 || :)
		echo "$c vs mock $m: $ae pixels differ, $fuzz by more than 10%"
	done
fi
