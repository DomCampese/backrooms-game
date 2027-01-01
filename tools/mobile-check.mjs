// Layout checks for web/shell.html, at the sizes a phone actually has.
//
// The shell is the only part of the game a screenshot of the world will not
// show you, and its two failure modes are both silent: a control that has
// drifted on top of another one still works, it just does the neighbour's job;
// and a splash screen whose content is taller than the viewport does not
// scroll, it clips, and ENTER is the first thing cut off.
//
//   node tools/mobile-check.mjs            # checks web/shell.html
//   node tools/mobile-check.mjs path.html  # or a built web/dist/index.html
//
// Needs playwright and a chromium. ESM import does not look at NODE_PATH, and
// in this sandbox playwright is installed globally rather than in the project,
// so fall back to the global root explicitly; otherwise the error is a bare
// ERR_MODULE_NOT_FOUND.
import { pathToFileURL } from 'node:url';
import { resolve } from 'node:path';
import { execSync } from 'node:child_process';

const pw = await import('playwright').catch(() => {
  const root = execSync('npm root -g', { encoding: 'utf8' }).trim();
  return import(pathToFileURL(resolve(root, 'playwright/index.js')).href);
});
// The global copy is CommonJS, so its exports arrive under `default`.
const { chromium } = pw.chromium ? pw : pw.default;

const file = process.argv[2] || 'web/shell.html';
const url = pathToFileURL(resolve(file)).href;

// Portrait and landscape of the same handsets, plus the desktop size every
// number in the HUD was authored against.
const SIZES = [
  { name: 'pixel portrait',   w: 412, h: 915 },
  { name: 'small portrait',   w: 360, h: 640 },
  { name: 'iphone portrait',  w: 390, h: 844 },
  { name: 'pixel landscape',  w: 915, h: 412 },
  { name: 'small landscape',  w: 640, h: 360 },
  // An iPhone on its side with Safari's bar AND the tab strip showing,
  // which is the shape the overlap was photographed on.
  { name: 'iphone landscape', w: 932, h: 300 },
  // Closed and saved to the Home Screen: the clock and camera cover the top
  // right, 155 px down, and the phone reports 84 px of the right side as
  // covered. Safari moves the page clear of them itself.
  { name: 'iphone duo',       w: 449, h: 678, right: 84 },
  { name: 'tablet',           w: 820, h: 1180 },
  { name: 'desktop',          w: 1440, h: 850 },
];

const fails = [];
const note = (size, msg) => fails.push(`${size.name} (${size.w}x${size.h}): ${msg}`);

const browser = await chromium.launch();

for (const size of SIZES) {
  const page = await browser.newPage({ viewport: { width: size.w, height: size.h } });
  if (size.right) {
    const cdp = await page.context().newCDPSession(page);
    await cdp.send('Emulation.setSafeAreaInsetsOverride', { insets: { right: size.right } });
  }
  // ?touch=1 forces the on-screen controls on, which is the only way to measure
  // them on a desktop browser.
  await page.goto(url + '?touch=1');
  await page.waitForTimeout(120);

  // ---- the controls must not overlap ------------------------------------
  const readBoxes = () => page.$$eval('#touch .tbtn, #touch #stick', els =>
    els.map(e => {
      const r = e.getBoundingClientRect();
      return { t: e.id || e.textContent.trim(), x: r.left, y: r.top, w: r.width, h: r.height };
    }));
  const checkBoxes = (boxes, stage, where, minTouch) => {
    if (boxes.length < 12) note(size, `${where}: expected 12 controls, measured ${boxes.length}`);
    for (let i = 0; i < boxes.length; i++)
      for (let j = i + 1; j < boxes.length; j++) {
        const a = boxes[i], b = boxes[j];
        if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h)
          note(size, `${where}: controls overlap: ${a.t} and ${b.t}`);
      }
    for (const b of boxes) {
      if (b.x < stage.left - 0.5 || b.y < stage.top - 0.5 ||
          b.x + b.w > stage.left + stage.w + 0.5 || b.y + b.h > stage.top + stage.h + 0.5)
        note(size, `${where}: control ${b.t} is outside the stage`);
      // A thumb needs something to land on. 40 CSS px is the usual floor, and
      // it applies to stages a real device actually produces. The squeezed
      // case below passes 0 deliberately: at 13 controls and a stage under
      // ~330 px tall, 40 px targets and no overlap are arithmetically
      // incompatible (40 / 0.12 = a 333 unit minimum), so that case exists to
      // prove the no-overlap invariant survives an extreme, not to set a size.
      if (minTouch && Math.min(b.w, b.h) < minTouch && b.t !== 'stick')
        note(size, `${where}: control ${b.t} is only ${Math.round(Math.min(b.w, b.h))} px`);
    }
  };
  const stageBox = () => page.evaluate(() => {
    const r = document.getElementById('stage').getBoundingClientRect();
    return { left: r.left, top: r.top, w: r.width, h: r.height };
  });
  checkBoxes(await readBoxes(), await stageBox(), 'full stage', 40);
  for (const b of await readBoxes())
    if (size.right && b.y < 155 && b.x + b.w > size.w - size.right + 0.5) note(size, `${b.t} is under the phone's clock`);

  // ...and not when the stage is much shorter than the viewport, which is the
  // case the first version of this check could not see. Playwright's viewport
  // IS the page viewport, so a stage here is a footer's height short of it and
  // anything keyed to vmin looks fine. A real iPhone in landscape is not like
  // that: Safari's layout viewport is the whole screen height while the
  // visible stage is about two thirds of it, and controls laid out in vmin
  // overlapped (JUMP on DRINK, MARK on LOAD, USE on AIM, photographed on an
  // iPhone). Squeeze the stage to that ratio and check the same rules.
  const squeezed = await page.evaluate(async () => {
    const st = document.getElementById('stage');
    // Measure BEFORE touching flex: `flex: 0 0 auto` collapses a flex item to
    // its content height, so reading clientHeight afterwards gives 132 px
    // rather than the 891 the stage actually had, and the "squeeze" becomes a
    // crush that proves nothing about a phone.
    const want = Math.round(st.clientHeight * 0.64);
    st.style.flex = '0 0 auto';
    st.style.height = want + 'px';
    await new Promise(r => setTimeout(r, 320));    // the shell's layout poll
    return st.clientHeight;
  });
  if (squeezed) {
    checkBoxes(await readBoxes(), await stageBox(), 'stage squeezed to 64%', 0);
    await page.evaluate(() => {
      const st = document.getElementById('stage');
      st.style.flex = ''; st.style.height = '';
    });
    await page.waitForTimeout(320);
  }

  // ---- the splash must not clip, and ENTER must be reachable -------------
  const gate = await page.evaluate(() => {
    const g = document.getElementById('gate');
    const s = document.getElementById('start');
    const gr = g.getBoundingClientRect(), sr = s.getBoundingClientRect();
    return {
      scrolls: g.scrollHeight > g.clientHeight + 1,
      // Is the button inside the gate's visible box as the page first loads?
      startVisible: sr.top >= gr.top - 0.5 && sr.bottom <= gr.bottom + 0.5,
      startH: sr.height,
      covers: gr.left <= 0 && gr.right >= window.innerWidth,
      hOverflow: document.documentElement.scrollWidth > window.innerWidth + 0.5,
      // Everything below the fold has to be reachable, which needs a scroller.
      overflowY: getComputedStyle(g).overflowY,
    };
  });
  if (gate.hOverflow) note(size, 'the page scrolls sideways');
  if (!gate.covers) note(size, 'the game shows beside the splash');
  if (gate.startH < 40) note(size, `ENTER is only ${Math.round(gate.startH)} px tall`);
  if (!gate.startVisible)
    note(size, 'ENTER is not on screen when the splash loads');
  if (gate.scrolls && gate.overflowY !== 'auto' && gate.overflowY !== 'scroll')
    note(size, 'the splash overflows and cannot be scrolled');

  // ---- the canvas must never be stretched --------------------------------
  // raylib picks the backing-store size on its own and it is not the element's
  // box; stand in for it here and check fitCanvas keeps the aspect ratio. The
  // symptom of getting this wrong is a world with the wrong field of view, not
  // a layout that looks broken, so nothing else would catch it.
  for (const [bw, bh] of [[1440, 850], [size.w, size.h], [640, 360]]) {
    const fit = await page.evaluate(async ([bw, bh]) => {
      const c = document.getElementById('canvas'), st = document.getElementById('stage');
      c.width = bw; c.height = bh;
      await new Promise(r => setTimeout(r, 320));     // the shell's fit poll
      return { w: parseFloat(c.style.width), h: parseFloat(c.style.height),
               aw: st.clientWidth, ah: st.clientHeight };
    }, [bw, bh]);
    if (!fit.w || !fit.h) { note(size, `canvas ${bw}x${bh} was never sized`); continue; }
    const want = bw / bh, got = fit.w / fit.h;
    if (Math.abs(want - got) / want > 0.02)
      note(size, `canvas ${bw}x${bh} drawn at ${fit.w}x${fit.h}: aspect ${got.toFixed(3)} not ${want.toFixed(3)}`);
    if (fit.w > fit.aw + 0.5 || fit.h > fit.ah + 0.5)
      note(size, `canvas ${bw}x${bh} overflows the stage at ${fit.w}x${fit.h}`);
  }

  // ---- the title card's "tap anywhere" has to be true --------------------
  // Game::updateMenu starts a run on touch.startGesture. Every case below is a
  // gesture a player makes on a title screen, and the last two are the ones
  // that must NOT count: a button has its own job, and a look drag across the
  // card is not a request to begin.
  const gestures = await page.evaluate(async ([w, h]) => {
    // The gate is what the player dismisses with ENTER; the controls are under
    // it and get no events until it goes. Hide it the way enter() does.
    document.getElementById('gate').classList.add('hidden');
    const layer = document.getElementById('touch');
    const t = Module.__touch;
    let id = 1;
    // Dispatch at the element actually under the point and let it bubble: the
    // handler reads e.target to tell a button press from open screen, so firing
    // everything at the layer would make every gesture look like open screen,
    // and the button cases would pass wrongly.
    const send = (type, x, y, pid) => {
      const el = document.elementFromPoint(x, y) || layer;
      el.dispatchEvent(new PointerEvent(type, {
        pointerId: pid, clientX: x, clientY: y, bubbles: true, cancelable: true }));
    };
    const gesture = (steps) => {
      t.startGesture = 0;
      const pid = id++;
      for (const [type, x, y] of steps) send(type, x, y, pid);
      return t.startGesture;
    };
    const mid = [w / 2, h * 0.32];              // open screen, clear of every control
    const btn = document.querySelector('#touch .tbtn').getBoundingClientRect();
    // The stick zone is the lower left; push well past STICK_PUSH.
    const sx = w * 0.18, sy = h * 0.78;
    return {
      midTap:   gesture([['pointerdown', ...mid], ['pointerup', ...mid]]),
      // a tap may move a few pixels
      sloppyTap: gesture([['pointerdown', ...mid],
                          ['pointermove', mid[0] + 6, mid[1] + 5],
                          ['pointerup', mid[0] + 6, mid[1] + 5]]),
      stickPush: gesture([['pointerdown', sx, sy], ['pointermove', sx + 90, sy - 90],
                          ['pointerup', sx + 90, sy - 90]]),
      stickTap:  gesture([['pointerdown', sx, sy], ['pointerup', sx, sy]]),
      button:    gesture([['pointerdown', btn.left + btn.width / 2, btn.top + btn.height / 2],
                          ['pointerup',   btn.left + btn.width / 2, btn.top + btn.height / 2]]),
      lookDrag:  gesture([['pointerdown', ...mid],
                          ['pointermove', mid[0] + 140, mid[1] + 40],
                          ['pointerup',   mid[0] + 140, mid[1] + 40]]),
      cancelled: gesture([['pointerdown', ...mid], ['pointercancel', ...mid]]),
    };
  }, [size.w, size.h]);
  for (const k of ['midTap', 'sloppyTap', 'stickPush', 'stickTap'])
    if (!gestures[k]) note(size, `${k} does not start the game`);
  for (const k of ['button', 'lookDrag', 'cancelled'])
    if (gestures[k]) note(size, `${k} starts the game and must not`);

  // ---- what the page tells the HUD is free is free, and idle hides buttons --
  const room = await page.evaluate(() => {
    const t = Module.__touch, c = document.getElementById('canvas').getBoundingClientRect();
    const [top, bottom, width, left] = t.room;
    const mid = c.left + c.width / 2, half = c.width * width / 2;
    const up = c.height > c.width, bad = [];
    for (const e of document.querySelectorAll('#touch .tbtn, #stick')) {
      const r = e.getBoundingClientRect();
      const inMiddle = r.right > mid - half + 1 && r.left < mid + half - 1
                    && r.bottom > c.top + top * c.height + 1 && r.top < c.bottom - bottom * c.height - 1;
      // The corner the items go in: left of the top buttons, as far down as they reach.
      const inCorner = up && r.left < c.left + left * c.width - 1 && r.top < c.top + top * c.height - 1;
      if (inMiddle || inCorner) bad.push(e.textContent || 'the stick');
    }
    const b = document.querySelector('#touch .tbtn').getBoundingClientRect();
    const at = () => !!document.elementFromPoint(b.left + b.width / 2, b.top + b.height / 2).closest('.tbtn');
    t.showControls(false); const hidden = !at();
    t.showControls(true);
    return { bad, hidden, shown: at() };
  });
  if (room.bad.length) note(size, `the HUD is told it can write under ${room.bad.join(', ')}`);
  if (!room.hidden || !room.shown) note(size, 'the buttons do not hide on the title and come back');

  // ---- a tap tells the game where it was, and a look drag does not ---------
  const tap = await page.evaluate(() => {
    const layer = document.getElementById('touch'), t = Module.__touch;
    const c = document.getElementById('canvas').getBoundingClientRect();
    const x = c.left + c.width * .2, y = c.top + c.height * .13;
    const go = (type, dx) => layer.dispatchEvent(new PointerEvent(type, {
      pointerId: 700, clientX: x + dx, clientY: y, bubbles: true, cancelable: true }));
    t.tap = null; go('pointerdown', 0); go('pointermove', 60); go('pointerup', 60);
    const drag = t.tap;
    go('pointerdown', 0); go('pointerup', 0);
    const at = t.tap; t.tap = null;
    return { drag, at };
  });
  if (tap.drag || !tap.at || Math.abs(tap.at[0] - .2) > .01 || Math.abs(tap.at[1] - .13) > .01)
    note(size, 'a tap on an item slot does not reach the game');

  // ---- three taps on REC open the dev panel, and its buttons pick a level --
  // Two taps, or three slow ones, must not: a player tapping the corner by
  // accident should never see it. A level button sets touch.gotoLevel to the
  // level + 1 (input_web.cpp reads it) and closes the panel.
  const dev = await page.evaluate(async () => {
    const panel = document.getElementById('dev');
    const t = Module.__touch;
    const c = document.getElementById('canvas').getBoundingClientRect();
    const x = c.left + 20, y = c.top + 18;     // on the REC mark
    let id = 1000;
    const tap = () => {
      const el = document.elementFromPoint(x, y);
      const pid = id++;
      for (const type of ['pointerdown', 'pointerup'])
        el.dispatchEvent(new PointerEvent(type, {
          pointerId: pid, clientX: x, clientY: y, bubbles: true, cancelable: true }));
    };
    const wait = ms => new Promise(r => setTimeout(r, ms));
    const out = {};
    tap(); tap(); out.two = !panel.hidden;
    await wait(600);
    tap(); await wait(500); tap(); await wait(500); tap(); out.slow = !panel.hidden;
    await wait(600);
    tap(); tap(); tap(); out.three = !panel.hidden;
    // the panel is on screen, inside the stage, and its buttons are tappable
    const pr = panel.getBoundingClientRect(), sr = document.getElementById('stage').getBoundingClientRect();
    out.inside = pr.top >= sr.top - 1 && pr.left >= sr.left - 1 && pr.bottom <= sr.bottom + 1;
    const btns = [...panel.querySelectorAll('button')];
    out.small = btns.filter(b => b.getBoundingClientRect().height < 40).length;
    t.gotoLevel = 0;
    btns[4].dispatchEvent(new PointerEvent('pointerup', { bubbles: true, cancelable: true }));
    out.goto = t.gotoLevel;
    out.closed = panel.hidden;
    return out;
  });
  if (dev.two) note(size, 'two taps on REC open the dev panel');
  if (dev.slow) note(size, 'three slow taps on REC open the dev panel');
  if (!dev.three) note(size, 'three taps on REC do not open the dev panel');
  if (dev.three && !dev.inside) note(size, 'the dev panel runs off the stage');
  if (dev.three && dev.small) note(size, `${dev.small} dev panel buttons are under 40 px`);
  if (dev.goto !== 5) note(size, `the theater button sets gotoLevel ${dev.goto}, not 5`);
  if (!dev.closed) note(size, 'the dev panel stays open after picking a level');

  // ---- one drag has to turn you a useful amount ---------------------------
  // The shell reports a look drag in the same pixels a mouse delta is, and
  // Game::updateLook multiplies by 0.0030 rad/px. So how far one thumb drag
  // turns is LOOK_GAIN * px * 0.0030, and a thumb cannot be lifted and
  // repositioned mid-drag. At the original 1.35 a full swipe across a phone was
  // a quarter turn. Check the product, not the constant, since either factor can
  // change.
  const RAD_PER_PX = 0.0030;
  const turn = await page.evaluate(async ([w, h]) => {
    const t = Module.__touch;
    const layer = document.getElementById('touch');
    const mid = [w / 2, h * 0.32];
    const send = (type, x, y) => {
      const el = document.elementFromPoint(x, y) || layer;
      el.dispatchEvent(new PointerEvent(type, {
        pointerId: 900, clientX: x, clientY: y, bubbles: true, cancelable: true }));
    };
    t.lookX = 0;
    send('pointerdown', mid[0], mid[1]);
    send('pointermove', mid[0] + 200, mid[1]);
    send('pointerup',   mid[0] + 200, mid[1]);
    return t.lookX;
  }, [size.w, size.h]);
  const deg = turn * RAD_PER_PX * 180 / Math.PI;
  if (!(deg > 60 && deg < 110))
    note(size, `a 200 px drag turns ${deg.toFixed(0)} deg, want 60-110`);

  // ---- sprint is past the ring, and walking full-tilt is not ---------------
  // The threshold is the edge of the drawn ring, so the player can see it. It
  // used to be at 0.66 of the radius, inside the ring, and easy to cross by
  // accident. Two probes: a thumb at 0.8 of the radius is walking at
  // full speed and must NOT be sprinting; one at 1.2 must be.
  const sprint = await page.evaluate(async ([w, h]) => {
    const t = Module.__touch, layer = document.getElementById('touch');
    const SPRINT_BIT = 512;
    const stick = document.getElementById('stick');
    const R = stick.offsetWidth / 2;
    // Grab the stick by its own rect. A point picked as a fraction of the
    // viewport landed on DUCK on a tall phone, so the probe pressed crouch
    // instead.
    const sr = stick.getBoundingClientRect();
    const gx = sr.left + sr.width / 2, gy = sr.top + sr.height / 2;
    const send = (type, x, y, pid) => {
      const el = document.elementFromPoint(x, y) || layer;
      el.dispatchEvent(new PointerEvent(type, {
        pointerId: pid, clientX: x, clientY: y, bubbles: true, cancelable: true }));
    };
    const at = (frac, pid) => {
      send('pointerdown', gx, gy, pid);
      send('pointermove', gx, gy - R * frac, pid);       // straight up
      // Read everything BEFORE the pointerup: lifting zeroes moveX/moveY and
      // releases the bit, so a reading taken after it is always 0.
      const out = { on: (t.down & SPRINT_BIT) !== 0,
                    lit: stick.classList.contains('run'),
                    move: Math.hypot(t.moveX, t.moveY) };
      send('pointerup', gx, gy - R * frac, pid);
      return out;
    };
    return { walk: at(0.8, 801), run: at(1.2, 802), R };
  }, [size.w, size.h]);
  if (sprint.walk.on) note(size, 'a thumb inside the ring sprints and must not');
  if (!sprint.run.on)  note(size, 'a thumb past the ring does not sprint');
  if (!sprint.run.lit) note(size, 'sprinting does not light the ring');
  // ...and walking at 0.8 of the radius is still full speed, because the
  // movement magnitude saturates at 0.72 and sprint must not be the only way
  // to move properly.
  if (sprint.walk.move < 0.99)
    note(size, `at 0.8 of the ring the stick reads ${sprint.walk.move.toFixed(2)}, want full`);

  await page.close();
}

// A touchscreen laptop reports maxTouchPoints in Chrome even though its
// primary pointer is a mouse or trackpad. Capability alone must not cover the
// desktop game with mobile controls; the primary-pointer media query decides.
const hybrid = await browser.newPage({ viewport: { width: 1440, height: 850 } });
await hybrid.addInitScript(() => {
  Object.defineProperty(Navigator.prototype, 'maxTouchPoints', {
    configurable: true,
    get: () => 10,
  });
});
await hybrid.goto(url);
const hybridTouch = await hybrid.evaluate(() => ({
  active: Module.__touch.active,
  visible: document.getElementById('touch').classList.contains('on'),
  coarse: matchMedia('(pointer: coarse)').matches,
  points: navigator.maxTouchPoints,
}));
if (hybridTouch.coarse)
  note({ name: 'hybrid desktop', w: 1440, h: 850 }, 'test browser unexpectedly has a coarse primary pointer');
if (hybridTouch.points !== 10)
  note({ name: 'hybrid desktop', w: 1440, h: 850 }, `could not simulate maxTouchPoints (got ${hybridTouch.points})`);
if (hybridTouch.active || hybridTouch.visible)
  note({ name: 'hybrid desktop', w: 1440, h: 850 }, 'touch capability enabled mobile controls with a fine primary pointer');
await hybrid.close();

// The other half of the classifier: an actual coarse-primary phone still gets
// controls automatically, without relying on the test-only query override.
const phoneContext = await browser.newContext({
  viewport: { width: 390, height: 844 },
  isMobile: true,
  hasTouch: true,
});
const phone = await phoneContext.newPage();
await phone.goto(url);
const phoneTouch = await phone.evaluate(() => ({
  active: Module.__touch.active,
  visible: document.getElementById('touch').classList.contains('on'),
  coarse: matchMedia('(pointer: coarse)').matches,
}));
if (!phoneTouch.coarse)
  note({ name: 'coarse phone', w: 390, h: 844 }, 'test browser did not expose a coarse primary pointer');
if (!phoneTouch.active || !phoneTouch.visible)
  note({ name: 'coarse phone', w: 390, h: 844 }, 'coarse primary pointer did not enable mobile controls');
await phoneContext.close();

await browser.close();

if (fails.length) {
  console.error('mobile-check FAILED:');
  for (const f of fails) console.error('  ' + f);
  process.exit(1);
}
console.log(`mobile-check OK - ${SIZES.length} viewports, controls and splash both clear`);
