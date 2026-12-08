#!/usr/bin/env node
// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Renders the splash SVG animation into PNG frames for encode_anim.py.
//
//   render-frames.mjs SVG WIDTH OUTDIR
//
// Intro: the first 6 s of the SVG timeline. Loop: 6 s of the resting state
// from t=6 s, with the slow `spin` held at its 6 s angle so the loop wraps
// cleanly (float 3 s and twinkle 2 s both divide 6 s). 25 fps, so 150 + 150
// frames at WIDTH x WIDTH*9/16 (rounded down to even).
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
const INTRO_MS = 6000;
const LOOP_MS = 6000;

function chromiumPath() {
  if (process.env.CHROMIUM) return process.env.CHROMIUM;
  const base = join(homedir(), '.cache/ms-playwright');
  const dir = readdirSync(base).find((d) => d.startsWith('chromium_headless_shell-'));
  const p = join(base, dir, 'chrome-headless-shell-linux64/chrome-headless-shell');
  if (!existsSync(p)) throw new Error(`no headless Chromium at ${p}`);
  return p;
}

const [svgPath, widthArg, outDir] = process.argv.slice(2);
if (!svgPath || !widthArg || !outDir) {
  console.error('usage: render-frames.mjs SVG WIDTH OUTDIR');
  process.exit(2);
}
const width = Number(widthArg);
const height = Math.floor((width * 9) / 16 / 2) * 2;
mkdirSync(outDir, { recursive: true });

const svg = readFileSync(svgPath, 'utf8')
  .replace(/width="640" height="360"/, `width="${width}" height="${height}"`);
const html = `<!doctype html><html><body style="margin:0;background:#0b0f14">${svg}</body></html>`;

const browser = await chromium.launch({ executablePath: chromiumPath() });
const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: 1 });
await page.setContent(html);
await page.evaluate(() => document.getAnimations().forEach((a) => a.pause()));

async function frame(t, holdSpin, name) {
  await page.evaluate(({ t, holdSpin, intro }) => {
    for (const a of document.getAnimations()) {
      const spin = a.animationName === 'spin';
      a.currentTime = holdSpin && spin ? intro : t;
    }
  }, { t, holdSpin, intro: INTRO_MS });
  await page.screenshot({ path: join(outDir, name), clip: { x: 0, y: 0, width, height } });
}

const step = 1000 / FPS;
for (let i = 0; i < (INTRO_MS / 1000) * FPS; i++) {
  await frame(i * step, false, `intro-${String(i).padStart(4, '0')}.png`);
}
for (let i = 0; i < (LOOP_MS / 1000) * FPS; i++) {
  await frame(INTRO_MS + i * step, true, `loop-${String(i).padStart(4, '0')}.png`);
}
await browser.close();
console.log(`${outDir}: ${width}x${height}, ${(INTRO_MS / 1000) * FPS}+${(LOOP_MS / 1000) * FPS} frames`);
