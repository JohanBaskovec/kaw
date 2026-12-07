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
