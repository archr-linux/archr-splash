#!/usr/bin/env node
// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Renders the splash SVG animation (assets/new_boot.svg, "Arrow Strike")
// into PNG frames for encode_anim.py.
//
//   render-frames.mjs SVG WIDTH OUTDIR [4:3]
//
// With 4:3 the frames are WIDTH x WIDTH*3/4 and show the whole 1440x1080
// art (view box 0 0 1440 1080): on 4:3 panels the logo comes out about 11 %
// bigger than in the 16:9 frames. The background is inset the same way, so
// its gradient has faded into the ground before the edges and before the
// boot-step band (bottom 12 %).
//
// The art is drawn 1440x1080 (4:3); the player's art box is 16:9
// (layout.c), so the frames show the view box -80 90 1600 900: the whole
// composition a little smaller, centred on the logo line, with the bottom
// 6 % clear of the boot-step line the player writes there on 16:9 panels.
// The background rect is inset in that box (BG), so its radial gradient,
// still centred on the logo line, has faded into its last stop before every
// edge and before the bottom 5 %: the page around it is that same colour,
// the player's ground (frame[0]) meets the art without a seam, and the
// boot-step band it paints over the bottom of the box on 16:9 panels covers
// only flat ground.
//
// Intro: the first 4.8 s of the timeline (everything has landed by 4.6 s).
// Loop: 3 s from there, two periods of the 1.5 s dot pulse, so it wraps
// cleanly. 25 fps: 120 + 75 frames at WIDTH x WIDTH*9/16 (rounded down to
// even).
//
// Needs playwright-core (NODE_PATH) and Playwright's headless Chromium in
// ~/.cache/ms-playwright (or CHROMIUM=/path/to/headless_shell).
import { readFileSync, mkdirSync, readdirSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { homedir } from 'node:os';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright-core');

const FPS = 25;
const INTRO_MS = 4800;
const LOOP_MS = 3000;
const WIDE = {
  view: { x: -80, y: 90, w: 1600, h: 900 },
  bg: { x: -40, y: 145, w: 1520, h: 790 },
};
const FOUR_THREE = {
  view: { x: 0, y: 0, w: 1440, h: 1080 },
  bg: { x: 40, y: 130, w: 1360, h: 820 },
};
const GROUND = '#010519'; // the gradient's last stop

function chromiumPath() {
  if (process.env.CHROMIUM) return process.env.CHROMIUM;
  const base = join(homedir(), '.cache/ms-playwright');
  const dir = readdirSync(base).find((d) => d.startsWith('chromium_headless_shell-'));
  const p = join(base, dir, 'chrome-headless-shell-linux64/chrome-headless-shell');
  if (!existsSync(p)) throw new Error(`no headless Chromium at ${p}`);
  return p;
}

function swap(text, from, to) {
  if (!text.includes(from)) throw new Error(`SVG changed: no ${from}`);
  return text.replace(from, to);
}

const [svgPath, widthArg, outDir, aspect] = process.argv.slice(2);
if (!svgPath || !widthArg || !outDir) {
  console.error('usage: render-frames.mjs SVG WIDTH OUTDIR [4:3]');
  process.exit(2);
}
const width = Number(widthArg);
const is43 = aspect === '4:3';
const { view: VIEW, bg: BG } = is43 ? FOUR_THREE : WIDE;
const height = is43 ? (width * 3) / 4 : Math.floor((width * 9) / 16 / 2) * 2;
mkdirSync(outDir, { recursive: true });

const box = `${VIEW.x} ${VIEW.y} ${VIEW.w} ${VIEW.h}`;
let svg = readFileSync(svgPath, 'utf8');
svg = swap(svg, 'viewBox="0 0 1440 1080" width="1440" height="1080"',
  `viewBox="${box}" width="${width}" height="${height}" preserveAspectRatio="xMidYMid slice"`);
svg = swap(svg, '<rect width="1440" height="1080" fill="url(#bg)">',
  `<rect x="${BG.x}" y="${BG.y}" width="${BG.w}" height="${BG.h}" fill="url(#bg)">`);
// The loading dots are r=4 in the 1440-wide art: about 1.6 px at 640 wide.
// Draw them 2.5x bigger and further apart, still above the bottom 6 %.
const DOTS = [
  ['cx="696" cy="935" r="4"', 'cx="684" cy="920" r="10"'],
  ['cx="720" cy="935" r="4"', 'cx="720" cy="920" r="10"'],
  ['cx="744" cy="935" r="4"', 'cx="756" cy="920" r="10"'],
];
for (const [from, to] of DOTS) svg = swap(svg, from, to);
const html = `<!doctype html><html><body style="margin:0;background:${GROUND};overflow:hidden">${svg}</body></html>`;

const browser = await chromium.launch({ executablePath: chromiumPath() });
const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: 1 });
await page.setContent(html);
await page.evaluate(() => document.getAnimations().forEach((a) => a.pause()));

async function frame(t, name) {
  await page.evaluate((t) => {
    for (const a of document.getAnimations()) a.currentTime = t;
  }, t);
  await page.screenshot({ path: join(outDir, name), clip: { x: 0, y: 0, width, height } });
}

const step = 1000 / FPS;
for (let i = 0; i < (INTRO_MS / 1000) * FPS; i++) {
  await frame(i * step, `intro-${String(i).padStart(4, '0')}.png`);
}
for (let i = 0; i < (LOOP_MS / 1000) * FPS; i++) {
  await frame(INTRO_MS + i * step, `loop-${String(i).padStart(4, '0')}.png`);
}
await browser.close();
console.log(`${outDir}: ${width}x${height}, ${(INTRO_MS / 1000) * FPS}+${(LOOP_MS / 1000) * FPS} frames`);
