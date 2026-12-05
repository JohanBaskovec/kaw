// Recordings (faithful mode): play in the page, save the recording, replay it
// with kaw-headless and check it reaches exactly the same state (WRAM hash).
// usage: node tests/web/record.cjs <build-web dir> <rom> <out dir> [native build dir, default build]
const { chromium } = require('playwright');
const { execFileSync } = require('child_process');
const http = require('http');
const fs = require('fs');
const path = require('path');

const [dir, rom, out, nativeDir = 'build'] = process.argv.slice(2);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
  const p = path.join(dir, decodeURIComponent(req.url.split('?')[0]) === '/' ? 'index.html' : req.url.split('?')[0]);
  fs.readFile(p, (err, data) => {
    if (err) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'application/octet-stream' });
    res.end(data);
  });
});

(async () => {
  fs.mkdirSync(out, { recursive: true });
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const context = await browser.newContext({ viewport: { width: 1000, height: 1100 }, acceptDownloads: true });
  const page = await context.newPage();
  const logs = [];
  page.on('console', (m) => logs.push(m.text()));
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.check('#faithful');
  await page.evaluate(() => { window.recs = []; Module.kawRecordingSaved = (name, text) => window.recs.push({ name, text }); });
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  if (!await page.isVisible('#record')) fail('no Save recording button in faithful mode');
  if (await page.isVisible('#music')) fail('"music at normal speed" shown in faithful mode');
  await page.waitForTimeout(6000);

  // into a level, then wander about, sped up for a while
  const tap = async (k, ms = 80) => { await page.keyboard.down(k); await page.waitForTimeout(ms); await page.keyboard.up(k); };
  for (let i = 0; i < 6; i++) { await tap('Enter'); await page.waitForTimeout(700); }
  await page.waitForTimeout(6000);
  await page.click('#speed button[data-speed="20"]');
  await page.locator('#canvas').focus();
  const keys = ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'KeyZ', 'KeyX'];
  for (let i = 0; i < 40; i++) await tap(keys[(i * 7 + 3) % keys.length], 60 + (i * 37) % 400);
  await page.click('#speed button[data-speed="10"]');
  await page.locator('#canvas').focus();
  const download = page.waitForEvent('download');
  await page.click('#record');
  const dl = await download;
  for (let i = 0; i < 20; i++) await tap(keys[(i * 5 + 1) % keys.length], 80 + (i * 53) % 300);
  await page.keyboard.press('F10');
  await page.waitForTimeout(500);
  const recs = await page.evaluate(() => window.recs);
  console.log('recordings:', recs.map((r) => `${r.name} (${r.text.length} bytes)`).join(', '), '; download:', dl.suggestedFilename());
  if (recs.length !== 2) fail('expected 2 recordings (button, F10), got ' + recs.length);
  if (!/^kaw-\d{8}-\d{6}\.inp$/.test(dl.suggestedFilename())) fail('download name ' + dl.suggestedFilename());

  for (let k = 0; k < recs.length; k++) {
    const file = path.join(out, `rec${k}.inp`);
    fs.writeFileSync(file, recs[k].text);
    const want = (recs[k].text.match(/^# wram ([0-9a-f]{16})$/m) || [])[1];
    const frames = (recs[k].text.match(/^frames (\d+)$/m) || [])[1];
    const presses = (recs[k].text.match(/^p\d+:/gm) || []).length;
    const res = execFileSync(path.join(nativeDir, 'kaw-headless'), [rom, '-N', 'off', '-I', file, '-S'], { encoding: 'utf8' });
    const got = (res.match(/([0-9a-f]{16})/g) || []).pop();
    console.log(`rec${k}: ${frames} frames, ${presses} changes, wram ${want}, replay ${got}`);
    if (!want || want !== got) fail(`rec${k}: the replay doesn't reach the recorded state`);
    if (presses < 20) fail(`rec${k}: too few button changes recorded`);
  }
  const errs = logs.filter((l) => /PAGEERROR|Aborted/.test(l));
  if (errs.length) fail('page errors: ' + errs.join(' | '));
  await browser.close();
  server.close();
  console.log(ok ? 'PASS' : 'FAILED');
  process.exit(ok ? 0 : 1);
})();
