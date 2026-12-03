// Mouse & keyboard controls test for the web build (headless Chromium via
// Playwright). usage: node tests/web/rts.cjs <build-web dir> <rom> <out dir>
// Plays into Training 1 with the joypad, picks "Mouse & keyboard" in the
// toolbar, then with the browser's own mouse and keyboard events: a click on
// the tent (unit picking) and on the status bar's troop box (a troop comes
// out), a click on the king (selected), a right click (he walks there and
// halts), A held (the camera scrolls), Space (back on the leader), a middle
// drag (the camera follows the drag), and no context menu.
const { chromium } = require('playwright');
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
  const page = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
  const peek = (a) => page.evaluate((a) => Module._kaw_web_peek16(a), a);
  const s16 = (v) => (v & 0x8000 ? v - 0x10000 : v);

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.uncheck('#wide');                 // the game's own 256 x 224 picture (positions below)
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
  for (let i = 0; i < 3; i++) {                // a Start press that landed in the level: resume
    await page.waitForTimeout(1200);
    if (await page.evaluate(() => Module._kaw_web_menu_screen()) !== 0xF200) break;
    await page.evaluate(() => Module._kaw_web_set_buttons(1 << 7));
    await page.waitForTimeout(120);
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
  }
  if (!(await page.evaluate(() => Module._kaw_web_in_level()))) fail('not in a level');

  await page.selectOption('#input', '2');
  await page.waitForTimeout(300);
  if (await page.evaluate(() => Module._kaw_web_input()) !== 2) fail('the toolbar didn\'t choose mouse & keyboard');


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

  // a point of the game's screen (256 x 224) -> page coordinates, as the
  // game draws its frame in the canvas (pixels 7:6 wide, letterboxed)
  const at = (gx, gy) => page.evaluate(([gx, gy]) => {
    const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
    const w = c.width, h = c.height, aspect = 256 * 7 / 6 / 239;
    let dw = w, dh = w / aspect;
    if (dh > h) { dh = h; dw = h * aspect; }
    const x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    const cx = x0 + (gx + 0.5) * dw / 256, cy = y0 + (gy + 0.5) * dh / 239;
    return [r.left + cx * r.width / w, r.top + cy * r.height / h];
  }, [gx, gy]);
  const click = async (gx, gy, button = 'left') => {
    const [x, y] = await at(gx, gy);
    await page.mouse.move(x, y);
    await page.waitForTimeout(100);
    await page.mouse.down({ button });
    await page.waitForTimeout(120);
    await page.mouse.up({ button });
  };

  const king0 = s16(await peek(KING));
  const cam0 = s16(await peek(CAM_X));
  console.log(`king at ${king0}, camera ${cam0}`);
  await click(195, 100);                       // the tent
  await page.waitForTimeout(800);
  if (await peek(CAM_MODE) !== 2) fail(`the tent didn't start unit picking (camera mode ${await peek(CAM_MODE)})`);
  await page.waitForTimeout(800);
  await click(128, 208);                       // the troop type's box
  await page.waitForTimeout(2500);
  const leader1 = await peek(LEADER);
  if (leader1 === KING) fail('no troop came out of the tent');
  await page.screenshot({ path: path.join(out, 'rts_troop.png') });
  await click(230, 122);                       // the king (his middle)
  await page.waitForTimeout(400);
  if (await peek(LEADER) !== KING) fail(`a click on the king didn't select him (leader ${(await peek(LEADER)).toString(16)})`);
  // the dotted path and the ring: yellow pixels (the game's own colours are never this one)
  const overlay = async () => {
    const png = (await page.locator('#canvas').screenshot()).toString('base64');
    return page.evaluate(async (png) => {
      const i = new Image(); i.src = 'data:image/png;base64,' + png; await i.decode();
      const g = document.createElement('canvas'); g.width = i.width; g.height = i.height;
      const x = g.getContext('2d'); x.drawImage(i, 0, 0);
      const d = x.getImageData(0, 0, g.width, g.height).data;
      let n = 0;
      for (let k = 0; k < d.length; k += 4) if (d[k] > 235 && d[k + 1] > 215 && d[k + 2] > 60 && d[k + 2] < 130) n++;
      return n;
    }, png);
  };
  const none = await overlay();
  await click(150, 108, 'right');              // walk there
  await page.waitForTimeout(500);
  const shown = await overlay();
  await page.screenshot({ path: path.join(out, 'rts_order.png') });
  console.log(`overlay pixels: ${none} before, ${shown} while walking`);
  if (shown < none + 150) fail(`no path and target drawn for the order (${none} -> ${shown})`);
  await page.waitForTimeout(5500);
  const after = await overlay();
  if (after > none + 30) fail(`the path and target are still drawn after arriving (${after})`);
  const king1 = s16(await peek(KING));
  console.log(`king walked to ${king1} (his middle ${king1 + 8}, point ${cam0 + 150})`);
  if (Math.abs(king1 + 8 - (cam0 + 150)) > 6) fail(`the right click didn't walk the king to the point (at ${king1})`);

  // the cursor: the computer's is hidden over the status bar (the game draws its own
  // pointer there) and shown over the play area
  const cursor = () => page.evaluate(() => getComputedStyle(document.getElementById('canvas')).cursor);
  await page.mouse.move(...(await at(128, 205)));
  await page.waitForTimeout(300);
  if (await cursor() !== 'none') fail(`the computer's cursor is shown over the status bar (${await cursor()})`);
  await page.mouse.move(...(await at(128, 90)));
  await page.waitForTimeout(300);
  if (await cursor() === 'none') fail('the computer\'s cursor is hidden over the play area');
  // the pointer at the canvas's very first column, and the browser saying it left
  // (it does at the window's last pixel): the camera keeps scrolling
  {
    const camA = s16(await peek(CAM_X));
    const [, ey] = await at(128, 90);
    const left = await page.evaluate(() => document.getElementById('canvas').getBoundingClientRect().left);
    await page.mouse.move(left, ey);
    await page.evaluate(() => document.documentElement.dispatchEvent(new MouseEvent('mouseleave')));
    await page.waitForTimeout(800);
    const camB = s16(await peek(CAM_X));
    if (!(camB < camA - 20)) fail(`the edge didn't scroll with the pointer at the very border (${camA} -> ${camB})`);
    await page.keyboard.press(' ');
    await page.waitForTimeout(600);
    await page.mouse.move(...(await at(128, 90)));
  }
  await page.mouse.move(...(await at(128, 90)));
  await page.keyboard.down('a');
  await page.waitForTimeout(700);
  await page.keyboard.up('a');
  const cam1 = s16(await peek(CAM_X));
  if (!(cam1 < cam0 - 30) || await peek(CAM_MODE) !== 7) fail(`A didn't scroll the camera (${cam0} -> ${cam1}, mode ${await peek(CAM_MODE)})`);
  await page.keyboard.press(' ');
  await page.waitForTimeout(800);
  { const m = await peek(CAM_MODE); if (m !== 1) fail(`Space didn't bring the camera back to the leader (camera mode ${m}, x ${s16(await peek(CAM_X))})`); }
  const cam2 = s16(await peek(CAM_X));
  const [dx0, dy0] = await at(60, 90), [dx1] = await at(160, 90);
  await page.mouse.move(dx0, dy0);
  await page.mouse.down({ button: 'middle' });
  await page.mouse.move(dx1, dy0, { steps: 10 });
  await page.waitForTimeout(200);
  await page.mouse.up({ button: 'middle' });
  const cam3 = s16(await peek(CAM_X));
  console.log(`middle drag of 100 game pixels: camera ${cam2} -> ${cam3}`);
  if (Math.abs((cam2 - cam3) - 100) > 4) fail(`the middle drag didn't move the camera with it (${cam2} -> ${cam3})`);
  const menu = await page.evaluate(() => {
    const e = new MouseEvent('contextmenu', { bubbles: true, cancelable: true });
    return document.getElementById('canvas').dispatchEvent(e);
  });
  if (menu) fail('the context menu isn\'t prevented');
  await page.screenshot({ path: path.join(out, 'rts.png') });

  // the speed buttons (x3 x5 x8 at the frame's top left): held, the game runs faster; let go, x1
  {
    const btn = await page.evaluate(() => {
      const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
      const w = c.width, h = c.height, aspect = 256 * 7 / 6 / 239;
      let dw = w, dh = w / aspect;
      if (dh > h) { dh = h; dw = h * aspect; }
      const x0 = (w - dw) / 2, y0 = (h - dh) / 2, s1 = dh / 239;
      const bh = Math.max(12 * s1, 30), bw = bh * 1.45, gap = bh * 0.22;
      const cx = x0 + gap + 2 * (bw + gap) + bw / 2, cy = y0 + gap + bh / 2;      // x8
      return [r.left + cx * r.width / w, r.top + cy * r.height / h, Module._kaw_web_speed_button_at(Math.round(cx), Math.round(cy))];
    });
    if (btn[2] !== 3) fail(`no x8 button at the top left (found ${btn[2]})`);
    const leader = await peek(LEADER);
    const rate = async () => { const f0 = await page.evaluate(() => Module._kaw_web_frame_count()); await page.waitForTimeout(1000); return (await page.evaluate(() => Module._kaw_web_frame_count())) - f0; };
    const normal = await rate();
    await page.mouse.move(btn[0], btn[1]);
    await page.mouse.down();
    const held = await rate();
    await page.mouse.up();
    await page.waitForTimeout(200);
    const after = await rate();
    console.log(`frames a second: ${normal} at x1, ${held} holding x8, ${after} let go`);
    if (held < normal * 2.5) fail(`holding x8 didn't speed the game up (${normal} -> ${held})`);
    if (after > normal * 1.5) fail(`letting go of x8 didn't go back to x1 (${after})`);
    if (await peek(LEADER) !== leader) fail('the click on the speed button reached the game (the leader changed)');
  }

  // an archers' attack (third box) chosen again stops; the box with the action on has a red cross
  {
    const red = async () => {
      const png = (await page.locator('#canvas').screenshot()).toString('base64');
      return page.evaluate(async (png) => {
        const i = new Image(); i.src = 'data:image/png;base64,' + png; await i.decode();
        const g = document.createElement('canvas'); g.width = i.width; g.height = i.height;
        const x = g.getContext('2d'); x.drawImage(i, 0, 0);
        const d = x.getImageData(0, Math.round(g.height * 0.8), g.width, Math.round(g.height * 0.2)).data;
        let n = 0;
        for (let k = 0; k < d.length; k += 4) if (d[k] > 215 && d[k + 1] < 90 && d[k + 2] < 80) n++;
        return n;
      }, png);
    };
    await page.keyboard.press(' ');              // the camera back on the leader, by the tent
    await page.waitForTimeout(800);
    await click(195, 100);                       // a new troop of archers (it's selected)
    await page.waitForTimeout(1600);
    await click(128, 208);
    await page.waitForTimeout(2500);
    if ((await peek(0x721 + (await peek(await peek(LEADER) + 0x20) & 0xFF))) !== 3) fail('no troop of archers selected');
    const before = await red();
    await click(96, 208);                        // the attack
    await page.waitForTimeout(1500);
    const on = await red();
    await page.screenshot({ path: path.join(out, 'rts_attack.png') });
    await click(96, 208);                        // again: it stops
    await page.waitForTimeout(800);
    const off = await red();
    console.log(`red cross pixels: ${before} before the attack, ${on} attacking, ${off} after choosing it again`);
    if (on < before + 40) fail('no red cross on the attack box while the archers hold their attack');
    if (off > before + 20) fail('the red cross is still shown after choosing the attack again');
  }

  // the minimap (top right, info.c): a click on its left end moves the camera there
  {
    const spot = await page.evaluate(() => {
      const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
      let first = null, last = null;
      for (let x = Math.floor(c.width * 0.5); x < c.width; x += 2)
        for (let y = 0; y < c.height * 0.3; y += 2)
          if (Module._kaw_web_minimap_at(x, y)) { if (!first) first = [x, y]; last = [x, y]; }
      if (!first) return null;
      const cx = first[0] + 4, cy = Math.round((first[1] + last[1]) / 2);
      return [r.left + cx * r.width / c.width, r.top + cy * r.height / c.height, last[0] - first[0]];
    });
    if (!spot) fail('no minimap shown');
    else {
      await page.screenshot({ path: path.join(out, 'rts_info.png') });
      const before = (await peek(0x9E) << 16) >> 16;
      await page.mouse.move(spot[0], spot[1]);
      await page.mouse.down(); await page.waitForTimeout(100); await page.mouse.up();
      await page.waitForTimeout(400);
      const after = (await peek(0x9E) << 16) >> 16;
      console.log(`minimap ${spot[2]} canvas pixels wide; camera x ${before} -> ${after} after a click on its left end`);
      if (after > before - 300) fail('a click on the minimap\'s left end didn\'t move the camera to the level\'s left');
      await page.keyboard.press(' ');            // (back to the leader)
      await page.waitForTimeout(800);
    }
  }

  // room above the level for the minimap (wide.c kaw_zoom_lift): scrolled up past the camera's
  // top limit (16 rows above the map), the view goes on up until the map's top shows below it
  {
    const top = () => page.evaluate(() => Module._kaw_web_view_top());
    await page.mouse.move(...(await at(128, 100)));
    await page.keyboard.down('w');
    await page.waitForTimeout(5000);
    await page.keyboard.up('w');
    await page.waitForTimeout(400);
    const up = await top(), cam = s16(await peek(0xA2));
    await page.screenshot({ path: path.join(out, 'rts_top.png') });
    await page.keyboard.press(' ');
    await page.waitForTimeout(800);
    const back = await top();
    console.log(`scrolled up: camera y ${cam}, view top ${up.toFixed(0)}; back on the leader: view top ${back.toFixed(0)}`);
    if (cam !== -16 || up > -30) fail('scrolling up didn\'t take the view above the level\'s top into the minimap\'s room');
    if (back < -16) fail('back on the leader the view is still above the camera\'s top limit');
  }

  // builders place what they build: the catapult's box shows its ghost under the pointer
  // (drawn over the map), a click places it, the troop walks there and builds it
  {
    const ghosts = () => page.evaluate(() => Module._kaw_web_build_ghosts());
    const catapults = () => page.evaluate(() => {
      let n = 0;
      const end = Module._kaw_web_peek16(0x5F);
      for (let i = 2; i < end && i < 0x100; i += 2) if (Module._kaw_web_peek16(Module._kaw_web_peek16(0x665 + i) + 0x24) === 0xD80D) n++;
      return n;
    });
    const shot = async () => (await page.locator('#canvas').screenshot());
    await click(32, 208);                        // the archers go home (a troop's place free for the builders)
    await page.waitForTimeout(3000);             // (the tent takes no click just after)
    await page.keyboard.press(' ');
    await page.waitForTimeout(800);
    await page.evaluate(() => Module._kaw_web_poke16(0x1FF0F, 5));   // (this level has no builders: 5 in the tent, 7F:FF0F)
    const s16 = (v) => (v << 16) >> 16;          // the tent on screen: its place ($E6 / $E8) from the camera ($9E / $A2)
    const tx = s16(await peek(0xE6)) - s16(await peek(0x9E)) - 5, ty = s16(await peek(0xE8)) - s16(await peek(0xA2)) - 14;
    await click(tx, ty - 30);                    // a new troop: builders (the tent's roof: archers stand at its door; its panel, second icon)
    await page.waitForTimeout(1600);
    await click(64, 208);
    await page.waitForTimeout(2500);
    if ((await peek(0x721 + (await peek(await peek(LEADER) + 0x20) & 0xFF))) !== 1) fail('no troop of builders selected');
    await click(64, 208);                        // the catapult's box: placing
    await page.waitForTimeout(300);
    const [mx, my] = await at(140, 120);
    await page.mouse.move(mx, my);
    await page.waitForTimeout(500);
    const g1 = await ghosts();
    await page.screenshot({ path: path.join(out, 'rts_ghost.png') });
    console.log(`ghosts while placing: ${g1}`);
    if (Math.floor(g1 / 10) !== 1 || g1 % 10 === 2) fail(`no ghost under the pointer while placing the catapult (${g1})`);
    const n0 = await catapults();
    await page.mouse.down(); await page.waitForTimeout(80); await page.mouse.up();
    await page.mouse.move(mx, my - 60);
    await page.waitForTimeout(300);
    const g2 = await ghosts();
    if (g2 !== 12) fail(`the placed catapult's ghost isn't shown (${g2})`);
    let built = false;
    for (let i = 0; i < 40 && !built; i++) { await page.waitForTimeout(500); built = (await catapults()) > n0; }
    await page.screenshot({ path: path.join(out, 'rts_built.png') });
    console.log(`catapult built: ${built}, ghosts after: ${await ghosts()}`);
    if (!built) fail('the builders didn\'t build the catapult where it was placed');
  }

  for (const l of logs) console.log(l);
  if (logs.length) ok = false;
  await browser.close();
  server.close();
  console.log(ok ? 'RTS TEST PASSED' : 'RTS TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
