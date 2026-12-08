// Hero mode test for the web build (headless Chromium via Playwright).
// usage: node tests/web/hero.cjs <build-web dir> <rom> <out dir>
// - the start screen's third choice runs hero mode, a game of its own: the
//   game's machine never runs, the game-only toolbar options are hidden, its
//   set-up screen is drawn
// - Enter starts a match: it steps 60 times a second, the view is drawn,
//   holding Right runs the hero; the mouse held left or right of him slashes
//   that way (the cursor hidden: the game draws a crosshair); Esc goes back
//   to the set-up screen
// - a click on Start (the mouse) starts a match too
// - on a touchscreen (a phone, landscape) the SNES pad is gone in hero mode,
//   a tap on Start starts a match,
//   and two sticks take the thumbs in a match: the left one runs the hero,
//   a short arc of the right one slashes (even after resting on it), pulling it left, holding it and
//   letting go lunges right; the sticks stay put, the buttons beside them; the builder gets a Piece button and his own stick label,
//   the dark mage a Power button and his
// - the choice is remembered; the enhanced game still starts as before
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

let ok = true;
const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
const RIGHT = 1 << 8;

async function open(browser, url, choose) {
  const page = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  page.logs = [];
  page.on('pageerror', (e) => page.logs.push('PAGEERROR ' + e.message));
  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  if (choose) await page.check(choose);
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 20000 });
  return page;
}

const heroScreen = (page) => page.evaluate(() => Module._kaw_web_hero_screen());
const steps = (page) => page.evaluate(() => Module._kaw_web_hero_steps());
async function waitUntil(test, ms) {
  const t0 = Date.now();
  while (!(await test())) {
    if (Date.now() - t0 > ms) return false;
    await new Promise((r) => setTimeout(r, 20));
  }
  return true;
}
// the share of the canvas (as shown) that isn't dark
async function litShare(page) {
  const shot = await page.locator('canvas').screenshot();
  return page.evaluate(async (b64) => {
    const im = new Image();
    im.src = 'data:image/png;base64,' + b64;
    await im.decode();
    const g = document.createElement('canvas');
    g.width = 64; g.height = 64;
    const x = g.getContext('2d'); x.drawImage(im, 0, 0, 64, 64);
    const d = x.getImageData(0, 0, 64, 64).data;
    let n = 0; for (let i = 0; i < d.length; i += 4) if (d[i] + d[i + 1] + d[i + 2] > 60) n++;
    return n / 4096;
  }, shot.toString('base64'));
}

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();

  const t0 = Date.now();
  const page = await open(browser, url, '#hero');
  console.log('hero mode loaded after', Date.now() - t0, 'ms (the ROM chosen to the set-up screen)');
  if (await heroScreen(page) !== 0) fail('hero set-up screen not shown (' + await heroScreen(page) + ')');
  await page.waitForTimeout(500);
  if (await page.evaluate(() => Module._kaw_web_frame_count()) !== 0) fail('the game\'s machine ran in hero mode');
  for (const id of ['#speed', '#music', '#wide', '#input', '#blood'])
    if (await page.isVisible(id)) fail(id + ' should be hidden in hero mode');
  if (!await page.isVisible('#fullscreen')) fail('full screen should stay');
  await page.screenshot({ path: path.join(out, 'web_hero_setup.png') });
  let lit = await litShare(page);
  console.log('set-up screen lit share:', lit.toFixed(2));
  if (lit < 0.5) fail('set-up screen looks empty');

  // Enter: Start is selected first
  await page.locator('canvas').focus();
  await page.keyboard.press('Enter');
  if (!await waitUntil(async () => await steps(page) >= 0, 5000)) fail('Enter did not start a match');
  else {
    const s0 = await steps(page);
    await page.waitForTimeout(1000);
    const s1 = await steps(page);
    console.log('steps in 1 s:', s1 - s0);
    if (s1 - s0 < 30 || s1 - s0 > 70) fail('a match should step about 60 times a second (' + (s1 - s0) + ')');
    await page.evaluate((m) => Module._kaw_web_set_buttons(m), RIGHT);
    await page.waitForTimeout(1500);
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
    await page.screenshot({ path: path.join(out, 'web_hero_play.png') });
    lit = await litShare(page);
    console.log('match lit share:', lit.toFixed(2));
    if (lit < 0.5) fail('the match view looks empty');
    // the AI players move: the other team's first hero (actor 8) has come our way from his tent
    const ex = await page.evaluate(() => Module._kaw_web_hero_actor_x(8));
    console.log('the other team\'s first hero (AI) at x ' + ex);
    if (!(ex > 0 && ex < 1900)) fail('the AI players should have moved away from their tent');
    // the mouse aims and strikes: held left of the hero, he slashes to the left; then to the right
    const cb = await page.locator('canvas').boundingBox();
    const local = (k) => page.evaluate((k) => Module._kaw_web_hero_local(k), k);
    for (const [side, fx] of [['left', 0.1], ['right', 0.9]]) {
      await page.mouse.move(cb.x + cb.width * fx, cb.y + cb.height * 0.5);
      await page.mouse.down();
      const slashed = await waitUntil(async () => await local(2) === 1, 1000);
      const ax = await local(0);
      if (side === 'right') await page.screenshot({ path: path.join(out, 'web_hero_slash.png') });
      await page.mouse.up();
      console.log('mouse ' + side + ': slash ' + slashed + ', aim x ' + ax);
      if (!slashed || (side === 'left' ? ax >= 0 : ax <= 0)) fail('a click ' + side + ' of the hero should slash that way');
      await page.waitForTimeout(400);
    }
    if (await page.evaluate(() => getComputedStyle(document.querySelector('canvas')).cursor) !== 'none') fail('the cursor should be hidden in a match (the crosshair instead)');
    await page.keyboard.press('Escape');
    if (!await waitUntil(async () => await heroScreen(page) === 0, 3000)) fail('Esc did not go back to the set-up screen');
  }

  // the mouse: a click on Start (the set-up screen's layout: a 224-line view,
  // as wide as the canvas's shape; the panel at 2/5 down, Start its 4th line)
  await page.waitForTimeout(300);
  const box = await page.locator('canvas').boundingBox();
  const vh = 224, rowY = Math.floor(vh * 2 / 5) + 8 + 3 * 14 + 7;
  await page.mouse.move(box.x + box.width / 2, box.y + box.height * rowY / vh);
  await page.waitForTimeout(200);
  await page.mouse.down();
  await page.waitForTimeout(100);
  await page.mouse.up();
  if (!await waitUntil(async () => await steps(page) >= 0, 3000)) fail('a click on Start did not start a match');
  await page.keyboard.press('Escape');
  await waitUntil(async () => await heroScreen(page) === 0, 3000);
  if (page.logs.length) { console.log(page.logs.join('\n')); fail('page errors'); }
  await page.context().close();

  // a touchscreen: the sticks
  {
    const ctx = await browser.newContext({ viewport: { width: 844, height: 390 }, hasTouch: true, isMobile: true, deviceScaleFactor: 1 });
    const tp = await ctx.newPage();
    tp.logs = [];
    tp.on('pageerror', (e) => tp.logs.push('PAGEERROR ' + e.message));
    await tp.goto(url);
    await tp.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
    await tp.check('#hero');
    await tp.setInputFiles('#file', rom);
    await tp.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 20000 });
    if (await tp.isVisible('#pad')) fail('the SNES pad should be hidden in hero mode on a touchscreen');
    const cdp = await ctx.newCDPSession(tp);
    const touch = (type, pts) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: pts.map(([x, y, id]) => ({ x, y, id })) });
    // a tap on Start starts a match (a finger lifted leaves the canvas at once:
    // the release must still count); the same layout as the mouse's click above
    {
      const tbox = await tp.locator('canvas').boundingBox();
      const vh = 224, rowY = Math.floor(vh * 2 / 5) + 8 + 3 * 14 + 7;
      await new Promise((r) => setTimeout(r, 300));
      await touch('touchStart', [[tbox.x + tbox.width / 2, tbox.y + tbox.height * rowY / vh, 9]]);
      await new Promise((r) => setTimeout(r, 60));
      await touch('touchEnd', []);
    }
    if (!await waitUntil(async () => await steps(tp) >= 0, 5000)) fail('touch: a tap on Start did not start a match');
    if (!await waitUntil(() => tp.evaluate(() => document.body.classList.contains('hero-match')), 2000) || !await tp.isVisible('#heroTouch'))
      fail('touch: the sticks are not shown in a match');
    const local = (k) => tp.evaluate((k) => Module._kaw_web_hero_local(k), k);
    const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
    // the sticks stay in the bottom corners; Back, Role beside them, on the screen
    const mid = (i) => tp.evaluate((i) => { const r = document.getElementById('hstick' + i).getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2, r.width / 2]; }, i);
    const [lx, ly, lr] = await mid(0), [rx, ry, rr] = await mid(1);
    const vp = tp.viewportSize();
    for (const [sel, sx] of [['.back', lx], ['.role', rx]]) {
      const b = await tp.locator('#heroTouch ' + sel).boundingBox();
      if (!b || b.x < 0 || b.y < 0 || b.x + b.width > vp.width || b.y + b.height > vp.height || Math.abs(b.x + b.width / 2 - sx) > rr * 3.5 || b.y + b.height < ry - rr * 2)
        fail('touch: the ' + sel + ' button should be on screen, beside its stick (' + JSON.stringify(b) + ')');
    }
    console.log('touch sticks at ' + [lx, ly].map(Math.round) + ' and ' + [rx, ry].map(Math.round) + ', radius ' + Math.round(rr));
    // the left stick, pushed right: he runs right
    const x0 = await local(4);
    await touch('touchStart', [[lx + 10, ly - 5, 1]]);     // (a thumb a little off its middle takes it)
    await touch('touchMove', [[lx + lr, ly, 1]]);
    await sleep(800);
    const x1 = await local(4);
    await tp.screenshot({ path: path.join(out, 'web_hero_touch.png') });
    await touch('touchEnd', []);
    console.log('touch left stick: x ' + x0 + ' -> ' + x1);
    if (!(x1 > x0 + 40)) fail('touch: the left stick pushed right should run the hero right');
    await sleep(400);
    // the stick stayed where it was
    const [lx2, ly2] = await mid(0);
    if (Math.abs(lx2 - lx) > 1 || Math.abs(ly2 - ly) > 1) fail('touch: the left stick should stay where it is');
    // the right stick: a short arc (an eighth of a turn and a bit, right to up-right) slashes
    const cx = rx, cy = ry, r = rr * 0.8;
    const arc = async (id, from, to, n, waitMs) => {   // (angles in turns, screen y down: negative is up)
      await touch('touchStart', [[cx + r * Math.cos(from * 2 * Math.PI), cy + r * Math.sin(from * 2 * Math.PI), id]]);
      if (waitMs) await sleep(waitMs);
      for (let i = 1; i <= n; i++) {
        const a = (from + (to - from) * i / n) * 2 * Math.PI;
        await touch('touchMove', [[cx + r * Math.cos(a), cy + r * Math.sin(a), id]]);
      }
      const ok = await waitUntil(async () => await local(2) === 1, 500);
      await touch('touchEnd', []);
      return ok;
    };
    const slashed = await arc(2, 0, -0.16, 4, 0);
    console.log('touch arc: slash ' + slashed);
    if (!slashed) fail('touch: a short arc of the right stick should slash');
    await sleep(600);
    // the thumb resting on the stick a moment (the lunge winds up), then swept: a slash all the same
    const swept = await arc(4, 0.5, 0.34, 4, 400);
    console.log('touch rest then sweep: slash ' + swept);
    if (!swept) fail('touch: resting on the right stick, then sweeping an arc, should slash');
    await sleep(600);
    // pulled left, held until loaded (he winds up: action 11), let go: a lunge to the right
    const x2 = await local(4);
    await touch('touchStart', [[cx - r * 0.5, cy, 3]]);
    await touch('touchMove', [[cx - r, cy, 3]]);
    const wound = await waitUntil(async () => await local(2) === 11, 1000);
    await sleep(800);
    await touch('touchMove', [[cx - r - 5, cy, 3]]);
    await touch('touchEnd', []);
    if (!wound) fail('touch: a pull held should wind up the lunge');
    const lunged = await waitUntil(async () => await local(2) === 3, 500);
    await sleep(400);
    const x3 = await local(4);
    console.log('touch pull and let go: lunge ' + lunged + ', x ' + x2 + ' -> ' + x3);
    if (!lunged || !(x3 > x2 + 30)) fail('touch: pulling the right stick left and letting go should lunge right');
    // Back goes to the set-up screen
    await tp.tap('#heroTouch .back');
    if (!await waitUntil(async () => await heroScreen(tp) === 0, 3000)) fail('touch: Back did not go back to the set-up screen');
    // the builder (a new match, at the tent: Role opens the wheel, the arrows
    // pick, Space takes): the Piece button shows, the right stick's label is his
    await tp.locator('canvas').focus();
    await tp.keyboard.press('Enter');
    if (!await waitUntil(async () => await steps(tp) >= 30, 5000)) fail('touch: no second match');
    await tp.tap('#heroTouch .role');
    await sleep(200);
    await tp.keyboard.down('ArrowLeft');   // (held a few frames: the wheel reads the key held)
    await sleep(100);
    await tp.keyboard.up('ArrowLeft');
    await sleep(100);
    await tp.keyboard.press('Space');
    if (!await waitUntil(async () => await local(5) === 1, 2000)) fail('touch: the role wheel did not make him the builder');
    if (!await waitUntil(() => tp.isVisible('#heroTouch .piece'), 1000)) fail('touch: the builder should have a Piece button');
    const lbl = await tp.textContent('#hstick1 .lbl');
    console.log('touch builder: Piece button shown, stick label "' + lbl + '"');
    if (!/build/.test(lbl)) fail('touch: the right stick should be labelled for the builder');
    await tp.tap('#heroTouch .piece');
    await sleep(100);
    // the dark mage (the wheel again, two to the left): the button is Power, the label his
    await tp.tap('#heroTouch .role');
    await sleep(200);
    for (let k = 0; k < 2; k++) {
      await tp.keyboard.down('ArrowLeft');
      await sleep(100);
      await tp.keyboard.up('ArrowLeft');
      await sleep(100);
    }
    await tp.keyboard.press('Space');
    if (!await waitUntil(async () => await local(5) === 6, 2000)) fail('touch: the role wheel did not make him the dark mage');
    if (!await waitUntil(async () => (await tp.textContent('#heroTouch .piece')) === 'Power' && /fireball/.test(await tp.textContent('#hstick1 .lbl')), 1000))
      fail('touch: the dark mage should have a Power button and his stick label');
    console.log('touch dark mage: "' + await tp.textContent('#heroTouch .piece') + '" button, stick label "' + await tp.textContent('#hstick1 .lbl') + '"');
    await tp.tap('#heroTouch .back');
    if (!await waitUntil(async () => await heroScreen(tp) === 0, 3000)) fail('touch: Back did not go back to the set-up screen');
    if (!await waitUntil(async () => !await tp.isVisible('#heroTouch .piece'), 1000)) fail('touch: the Piece button should be gone out of a match');
    if (tp.logs.length) { console.log(tp.logs.join('\n')); fail('touch: page errors'); }
    await ctx.close();
  }

  // the choice is remembered (the radio, on the next visit); the enhanced game runs as before
  const p2 = await (await browser.newContext()).newPage();
  await p2.goto(url);
  await p2.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await p2.evaluate(() => { localStorage.setItem('kaw.mode', '2'); });
  await p2.reload();
  await p2.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  const mode = await p2.evaluate(() => document.querySelector('input[name=mode]:checked').id);
  const key = await p2.evaluate(() => Object.keys(localStorage).join(','));
  if (mode !== 'hero') fail('the stored choice was not restored (' + mode + '; keys ' + key + ')');
  await p2.check('#enhanced');
  await p2.setInputFiles('#file', rom);
  await p2.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 20000 });
  await p2.waitForTimeout(1000);
  if (await p2.evaluate(() => Module._kaw_web_frame_count()) < 10) fail('the enhanced game did not run');
  if (await p2.evaluate(() => Module._kaw_web_hero_screen()) !== -1) fail('hero mode ran in the enhanced game');
  await p2.context().close();

  await browser.close();
  server.close();
  console.log(ok ? 'HERO TEST PASSED' : 'HERO TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
