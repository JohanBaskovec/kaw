// Touch controls test for the web build (Playwright, Pixel 7 emulation, touch events through the
// DevTools protocol). usage: node tests/web/touch.cjs <build-web dir> <rom> <out dir>
// Plays into Training 1 with the joypad, picks Input "Touch" (no SNES Mouse in the list, the
// on-screen pad goes), then with touches: a tap on the tent opens unit picking and a tap on the
// status bar recruits a troop, a tap selects the king, a long press walks him to the point (the ring
// shows while holding), a one-finger drag scrolls the camera, a pinch zooms and does nothing else.
const { chromium, devices } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');

const [dir, rom, out] = process.argv.slice(2);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
  const p = path.join(dir, decodeURIComponent(req.url.split('?')[0]) === '/' ? 'index.html' : req.url.split('?')[0]);
  fs.readFile(p, (err, data) => {
    if (err) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'application/octet-stream' });
    res.end(data);
  });
});

const LEADER = 0xFC, CAM_X = 0x9E, CAM_MODE = 0x1646F, KING = 0x091D;

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const ctx = await browser.newContext({ ...devices['Pixel 7'] });
  const page = await ctx.newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
  const peek = (a) => page.evaluate((a) => Module._kaw_web_peek16(a), a);
  const s16 = (v) => (v & 0x8000 ? v - 0x10000 : v);
  const cdp = await ctx.newCDPSession(page);
  const touch = (type, pts) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: pts });

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.reload();
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  const opts = await page.evaluate(() => Array.from(document.querySelectorAll('#input option')).map((o) => o.textContent));
  console.log('Input options on the phone:', opts.join(' / '));
  if (opts.join() !== 'Joypad,Touch') fail(`the phone's Input list should be Joypad / Touch (${opts})`);
  await page.uncheck('#wide');
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page.evaluate(() => Module._kaw_web_set_speed(30));
  for (;;) {
    const f = await page.evaluate(() => Module._kaw_web_frame_count());
    if (f > 1600) break;
    const press = f >= 700 && f <= 1280 && (Math.floor(f) - 700) % 40 < 3;
    await page.evaluate((p) => Module._kaw_web_set_buttons(p ? 1 << 12 : 0), press);
    await page.waitForTimeout(5);
  }
  await page.evaluate(() => { Module._kaw_web_set_buttons(0); Module._kaw_web_set_speed(10); });
  for (let i = 0; i < 3; i++) {
    await page.waitForTimeout(1200);
    if (await page.evaluate(() => Module._kaw_web_menu_screen()) !== 0xF200) break;
    await page.evaluate(() => Module._kaw_web_set_buttons(1 << 7));
    await page.waitForTimeout(120);
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
  }
  if (!(await page.evaluate(() => Module._kaw_web_in_level()))) fail('not in a level');
  if (await page.evaluate(() => getComputedStyle(document.getElementById('pad')).display) === 'none') fail('the pad should show with the joypad input');

  await page.selectOption('#input', '2');
  await page.waitForTimeout(400);
  if (await page.evaluate(() => Module._kaw_web_input()) !== 2) fail('Touch wasn\'t chosen');
  if (await page.evaluate(() => getComputedStyle(document.getElementById('pad')).display) !== 'none') fail('the on-screen pad is still shown with touch controls');


  // Full screen: SDL's web backend used to take the page's full screen for its own window, so the
  // picture came out stretched / cropped (or gone on a phone). The drawing buffer must follow the
  // canvas, and the picture must still be drawn, in full screen and after leaving it.
  {
    const stageState = async () => {
      const png = (await page.screenshot()).toString('base64');
      return page.evaluate(async (png) => {
        const st = document.getElementById('stage').getBoundingClientRect(), c = document.getElementById('canvas'), cr = c.getBoundingClientRect();
        const i = new Image(); i.src = 'data:image/png;base64,' + png; await i.decode();
        const k = i.width / innerWidth, g = document.createElement('canvas'); g.width = i.width; g.height = i.height;
        const x = g.getContext('2d'); x.drawImage(i, 0, 0);
        const d = x.getImageData(Math.round(st.left * k), Math.round(st.top * k), Math.round(st.width * k), Math.round(st.height * k)).data;
        let n = 0; for (let p = 0; p < d.length; p += 4) if (d[p] + d[p + 1] + d[p + 2] > 60) n++;
        return { lit: 100 * n / (d.length / 4), same: Math.abs(c.width - cr.width) <= 1 && Math.abs(c.height - cr.height) <= 1, size: `${c.width}x${c.height} vs ${Math.round(cr.width)}x${Math.round(cr.height)}` };
      }, png);
    };
    const before = await stageState();
    await page.click('#fullscreen');
    await page.waitForTimeout(1500);
    const full = await stageState();
    await page.evaluate(() => document.exitFullscreen());
    await page.waitForTimeout(1500);
    const after = await stageState();
    console.log(`full screen: picture ${before.lit.toFixed(0)}% -> ${full.lit.toFixed(0)}% -> ${after.lit.toFixed(0)}%, canvas ${full.size}`);
    if (!full.same) fail(`in full screen the canvas's drawing buffer doesn't follow its size (${full.size})`);
    if (!after.same) fail(`after leaving full screen the canvas's drawing buffer doesn't follow its size (${after.size})`);
    if (full.lit < before.lit * 0.6) fail(`the picture is gone or cut in full screen (${before.lit.toFixed(0)}% -> ${full.lit.toFixed(0)}% lit)`);
    if (after.lit < before.lit * 0.6) fail(`the picture is gone or cut after leaving full screen (${after.lit.toFixed(0)}% lit)`);
  }

  // game screen (256 x 224) -> client coordinates
  const at = (gx, gy) => page.evaluate(([gx, gy]) => {
    const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
    const w = c.width, h = c.height, aspect = 256 * 7 / 6 / 239;
    let dw = w, dh = w / aspect;
    if (dh > h) { dh = h; dw = h * aspect; }
    const x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    return [r.left + (x0 + (gx + 0.5) * dw / 256) * r.width / w, r.top + (y0 + (gy + 0.5) * dh / 239) * r.height / h];
  }, [gx, gy]);
  const tap = async (gx, gy) => {
    const [x, y] = await at(gx, gy);
    await touch('touchStart', [{ x, y }]);
    await page.waitForTimeout(70);
    await touch('touchEnd', []);
  };

  const cam0 = s16(await peek(CAM_X));
  await tap(195, 100);                         // the tent
  await page.waitForTimeout(1500);
  if (await peek(CAM_MODE) !== 2) fail(`a tap on the tent didn't start unit picking (camera mode ${await peek(CAM_MODE)})`);
  await tap(128, 208);                         // a troop type on the status bar
  await page.waitForTimeout(2500);
  if (await peek(LEADER) === KING) fail('a tap on the status bar gave no troop');
  await tap(230, 122);                         // the king
  await page.waitForTimeout(500);
  if (await peek(LEADER) !== KING) fail(`a tap on the king didn't select him (leader ${(await peek(LEADER)).toString(16)})`);

  // a long press: the ring shows while holding, then he walks there
  {
    const [x, y] = await at(150, 108);
    await touch('touchStart', [{ x, y }]);
    await page.waitForTimeout(350);
    const ring = await page.evaluate(() => getComputedStyle(document.getElementById('lp')).display);
    if (ring === 'none') fail('no ring while holding the finger down');
    await page.waitForTimeout(450);
    await touch('touchEnd', []);
    await page.waitForTimeout(5500);
    const king = s16(await peek(KING));
    console.log(`long press at point ${cam0 + 150}: the king's middle is at ${king + 8}`);
    if (Math.abs(king + 8 - (cam0 + 150)) > 6) fail(`a long press didn't walk the king to the point (middle at ${king + 8})`);
  }

  // a drag: the world follows the finger (the camera goes the other way)
  await page.keyboard.press(' ');
  await page.evaluate(() => { Module._kaw_web_set_buttons(0); });
  await tap(20, 20);                           // (nothing there: only checks the tap doesn't do harm)
  await page.waitForTimeout(300);
  {
    const camA = s16(await peek(CAM_X));
    const [x0, y0] = await at(60, 60), [x1] = await at(160, 60);
    await touch('touchStart', [{ x: x0, y: y0 }]);
    for (let i = 1; i <= 10; i++) { await touch('touchMove', [{ x: x0 + (x1 - x0) * i / 10, y: y0 }]); await page.waitForTimeout(30); }
    await touch('touchEnd', []);
    await page.waitForTimeout(300);
    const camB = s16(await peek(CAM_X));
    console.log(`a drag of 100 game pixels: camera ${camA} -> ${camB}`);
    if (Math.abs((camA - camB) - 100) > 6) fail(`a drag didn't scroll the camera with the finger (${camA} -> ${camB})`);
    const leader = await peek(LEADER);
    if (leader !== KING) fail('the drag changed the selection');
  }

  // two fingers dragged together (same distance): the camera follows their middle, no zoom, no selection
  {
    const camA = s16(await peek(CAM_X)), z0 = await page.evaluate(() => Module._kaw_web_zoom_level());
    const [xa, ya] = await at(150, 60), [xb] = await at(170, 60), [xa2] = await at(50, 60), [xb2] = await at(70, 60);
    await touch('touchStart', [{ x: xa, y: ya, id: 1 }, { x: xb, y: ya, id: 2 }]);
    for (let i = 1; i <= 10; i++) {
      const d = i / 10;
      await touch('touchMove', [{ x: xa + (xa2 - xa) * d, y: ya, id: 1 }, { x: xb + (xb2 - xb) * d, y: ya, id: 2 }]);
      await page.waitForTimeout(30);
    }
    await touch('touchEnd', []);
    await page.waitForTimeout(400);
    const camB = s16(await peek(CAM_X)), z1 = await page.evaluate(() => Module._kaw_web_zoom_level());
    console.log(`two fingers dragged 100 game pixels left: camera ${camA} -> ${camB}, zoom ${z0.toFixed(2)} -> ${z1.toFixed(2)}`);
    if (Math.abs((camB - camA) - 100) > 8) fail(`a two-finger drag didn't scroll the camera with the fingers (${camA} -> ${camB})`);
    if (Math.abs(z1 - z0) > 0.05) fail(`a two-finger drag changed the zoom (${z0} -> ${z1})`);
    if (await peek(LEADER) !== KING) fail('the two-finger drag changed the selection');
  }

  // a pinch: zoom, and no tap or long press from the fingers
  {
    const z0 = await page.evaluate(() => Module._kaw_web_zoom_level());
    const [cx, cy] = await at(128, 90);
    await touch('touchStart', [{ x: cx - 30, y: cy, id: 1 }, { x: cx + 30, y: cy, id: 2 }]);
    await page.waitForTimeout(100);
    for (let i = 1; i <= 8; i++) {
      await touch('touchMove', [{ x: cx - 30 - i * 8, y: cy, id: 1 }, { x: cx + 30 + i * 8, y: cy, id: 2 }]);
      await page.waitForTimeout(40);
    }
    await page.waitForTimeout(600);                  // (longer than a long press)
    await touch('touchEnd', []);
    await page.waitForTimeout(1200);
    const z1 = await page.evaluate(() => Module._kaw_web_zoom_level());
    console.log(`pinch: zoom ${z0.toFixed(2)} -> ${z1.toFixed(2)}`);
    if (!(z1 > z0 * 1.3)) fail(`a pinch didn't zoom in (${z0} -> ${z1})`);
    if (await peek(LEADER) !== KING) fail('the pinch changed the selection');
  }
  await page.screenshot({ path: path.join(out, 'touch.png') });

  // the speed buttons: a finger on x5 (top left) speeds the game up while it's there, and no tap
  {
    const btn = await page.evaluate(() => {
      const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
      for (let y = 0; y < 120; y += 2) for (let x = 0; x < c.width; x += 2)
        if (Module._kaw_web_speed_button_at(x, y) === 2) return [r.left + (x + 12) * r.width / c.width, r.top + (y + 12) * r.height / c.height];
      return null;
    });
    if (!btn) fail('no x5 button at the top left with touch controls');
    else {
      const rate = async () => { const f0 = await page.evaluate(() => Module._kaw_web_frame_count()); await page.waitForTimeout(1000); return (await page.evaluate(() => Module._kaw_web_frame_count())) - f0; };
      const normal = await rate();
      await touch('touchStart', [{ x: btn[0], y: btn[1] }]);
      const held = await rate();
      await touch('touchEnd', []);
      await page.waitForTimeout(300);
      const after = await rate();
      console.log(`speed button x5 (touch): ${normal} -> ${held} -> ${after} frames a second`);
      if (held < normal * 2) fail(`a finger on x5 didn't speed the game up (${normal} -> ${held})`);
      if (after > normal * 1.5) fail(`lifting the finger didn't go back to x1 (${after})`);
      if (await peek(LEADER) !== KING) fail('the finger on the speed button reached the game');
    }
  }

  for (const l of logs) console.log(l);
  if (logs.length) ok = false;
  await browser.close();
  server.close();
  console.log(ok ? 'TOUCH TEST PASSED' : 'TOUCH TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
