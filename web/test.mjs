// Plays target/web in headless Chromium with real input. Needs a network
// connection only with TILES=1.  node web/test.mjs [chromium]
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtemp, readFile, readdir, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { serve } from './serve.mjs';

const server = await serve();
const profile = await mkdtemp(join(tmpdir(), 'planet-web-'));
const browser = spawn(process.argv[2] ?? 'chromium', ['--headless', '--no-sandbox', '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader', '--disable-dev-shm-usage', `--user-data-dir=${profile}`, '--remote-debugging-port=0',
  'about:blank'], { stdio: 'ignore' });
const gone = new Promise(ok => browser.once('exit', ok));
const sleep = ms => new Promise(ok => setTimeout(ok, ms));
let ws;
try {
  let port;
  for (let n = 0; n < 200 && !port; ++n)
    port = await readFile(join(profile, 'DevToolsActivePort'), 'utf8').then(s => s.split('\n')[0], () => sleep(50));
  const pages = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  ws = new WebSocket(pages.find(p => p.type === 'page').webSocketDebuggerUrl);
  await new Promise((ok, bad) => { ws.onopen = ok; ws.onerror = bad; });
  const pending = new Map(), errors = [];
  let id = 0;
  ws.onmessage = ({ data }) => {
    const m = JSON.parse(data);
    if (m.method === 'Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.exception?.description);
    if (m.method === 'Runtime.consoleAPICalled' && m.params.type === 'error') errors.push(m.params.args.map(a => a.value ?? a.description).join(' '));
    pending.get(m.id)?.(m);
  };
  const send = (method, params = {}) => new Promise(ok => { pending.set(++id, ok); ws.send(JSON.stringify({ id, method, params })); });
  const run = async expression => {
    const { result } = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (result.exceptionDetails) throw Error(`${expression}: ${result.exceptionDetails.exception?.description}`);
    return result.result.value;
  };
  const until = async (expression, seconds = 20) => {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(25)) if (await run(expression)) return;
    throw Error(`timed out: ${expression}\n${errors.join('\n')}`);
  };
  const mouse = (type, x, y, more = {}) => send('Input.dispatchMouseEvent', { type, x, y, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount: 1, ...more });
  const click = async (x, y) => {
    await mouse('mouseMoved', x, y, { button: 'none', buttons: 0 });
    await sleep(100);
    await mouse('mousePressed', x, y);
    await sleep(100);
    await mouse('mouseReleased', x, y);
    await sleep(100);
  };
  const key = (type, letter) => send('Input.dispatchKeyEvent', { type, code: 'Key' + letter, key: letter.toLowerCase(), windowsVirtualKeyCode: letter.charCodeAt(0) });
  const shot = async name => writeFile(new URL(`../target/web-${name}.png`, import.meta.url),
    Buffer.from((await send('Page.captureScreenshot')).result.data, 'base64'));
  const LAT = 0, LON = 1; // params.hpp

  await send('Runtime.enable');
  await send('Emulation.setDeviceMetricsOverride', { width: 1100, height: 760, deviceScaleFactor: 1, mobile: false });
  await send('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: profile });
  await send('Page.navigate', { url: `http://localhost:${server.address().port}/` });
  await until(`document.readyState === 'complete' && typeof ready !== 'undefined' && ready`, 60);
  await click(...await run(`(r => [r.x + r.width / 2, r.y + r.height / 2])(play.getBoundingClientRect())`));
  await until('Module._web_blocks() > 20');
  assert.equal(await run('Module._web_peak()'), 0, 'silent without notes');

  await key('keyDown', 'A');
  await until('Module._web_peak() > 0.01');
  // Fly by dragging the terrain while the note sounds.
  const from = await run(`[Module._web_get(${LAT}), Module._web_get(${LON})]`);
  await run('window.before = [Module._web_blocks(), performance.now(), Module._web_builds(), Module._web_late()]');
  await mouse('mousePressed', 500, 250);
  for (let i = 0; i < 90; ++i) { await mouse('mouseMoved', 500 + i, 250 + i / 2); await sleep(33); }
  await mouse('mouseReleased', 590, 295);
  await sleep(100);
  const to = await run(`[Module._web_get(${LAT}), Module._web_get(${LON})]`);
  assert.notDeepEqual(to, from, 'the drag flies');
  const [blocks, ms, builds, late] = await run('[Module._web_blocks(), performance.now(), Module._web_builds(), Module._web_late()].map((v, i) => v - before[i])');
  assert.ok(builds > 20, `only ${builds} scans in the flight`);
  const slowest = await run('Module._web_max_build_ms()');
  await shot('mars');
  await key('keyUp', 'A');
  await until('Module._web_peak() < 0.0001');

  // The page's piano, and letting go outside it.
  const piano = await run(`(r => [r.x + 5, r.bottom - 10])(keyAt[36].getBoundingClientRect())`);
  await mouse('mousePressed', ...piano);
  await until('Module._web_peak() > 0.01');
  await mouse('mouseReleased', ...piano);
  await until('Module._web_peak() < 0.0001 && held.size === 0');

  // By touch, twice, without the browser's own double tap.
  await run(`window.touches = []; for (const t of ['touchstart', 'touchend']) addEventListener(t, e => touches.push(e.defaultPrevented))`);
  for (let i = 0; i < 2; ++i) {
    await send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: piano[0], y: piano[1] }] });
    await until('Module._web_peak() > 0.01');
    await send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    await until('Module._web_peak() < 0.0001 && held.size === 0');
  }
  assert.deepEqual(await run('touches'), [true, true, true, true], 'touches are not left to the browser');

  // One finger holds a key while another flies.
  const finger = { x: piano[0], y: piano[1], id: 0 };
  await send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [finger] });
  await until('Module._web_peak() > 0.01');
  const start = await run(`[Module._web_get(${LAT}), Module._web_get(${LON})]`);
  await send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [finger, { x: 500, y: 250, id: 1 }] });
  for (let i = 1; i <= 20; ++i) {
    await sleep(33);
    await send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [finger, { x: 500 + 3 * i, y: 250 + 2 * i, id: 1 }] });
  }
  await sleep(100);
  assert.notDeepEqual(await run(`[Module._web_get(${LAT}), Module._web_get(${LON})]`), start, 'a second finger flies');
  assert.equal(await run('held.size'), 1, 'the key is still held');
  await send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
  await until('Module._web_peak() < 0.0001 && held.size === 0');

  // Export Wavetable, at the right under the link to the map.
  await click(1100 - 60, 77);
  let wt;
  for (let n = 0; n < 100 && !wt; ++n, await sleep(50)) wt = (await readdir(profile)).find(f => f.endsWith('.wt'));
  assert.ok(wt, 'no .wt download');
  const file = await readFile(join(profile, wt));
  assert.equal(file.toString('latin1', 0, 4), 'vawt');
  assert.equal(file.length, 12 + 64 * 2048 * 4);

  await click(40, 19); // Earth, at the Grand Canyon, which is built in
  await until('Module._web_earth()');
  await key('keyDown', 'A');
  await until('Module._web_peak() > 0.01');
  await key('keyUp', 'A');
  if (process.env.TILES) {
    await run(`Module._web_test_stream()`);
    await until('Module._web_tiles() === 9', 60);
  }
  await shot('earth');
  assert.deepEqual(errors, []);
  console.log(`flight: ${builds} scans, ${late} late, slowest ${slowest.toFixed(1)} ms; ${(blocks / ms * 1000).toFixed(0)} blocks/s; saved "${wt}"`);
  console.log(`web${process.env.TILES ? ' with tiles' : ''} passed`);
} finally {
  ws?.close();
  browser.kill();
  await gone;
  server.close();
  await rm(profile, { recursive: true, force: true, maxRetries: 5 });
}
