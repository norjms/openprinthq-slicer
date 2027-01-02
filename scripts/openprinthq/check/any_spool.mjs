// Send to hub: any loaded spool can print any filament, with a word about it and nothing in the way. The page runs in a
// browser with a made-up hub behind it; nothing here reaches a hub or a printer.
//
//   node any_spool.mjs PLAYWRIGHT_CORE PICTURES [chromium|webkit]
//
// PLAYWRIGHT_CORE is the folder of the playwright-core package. Ends with 1 when a check fails.
import http from 'node:http';
import { readFileSync, existsSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const [core, out, kind = 'webkit'] = process.argv.slice(2);
const browsers = await import(pathToFileURL(join(resolve(core), 'index.mjs')));
const root = resolve(dirname(fileURLToPath(import.meta.url)), '../../../resources/web/openprinthq');
const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', woff2: 'font/woff2', png: 'image/png', svg: 'image/svg+xml' };
const files = http.createServer((q, r) => {
  const file = join(root, new URL(q.url, 'http://x').pathname);
  if (!file.startsWith(root) || !existsSync(file)) return r.writeHead(404).end();
  r.writeHead(200, { 'content-type': types[file.split('.').pop()] || 'application/octet-stream' }).end(readFileSync(file));
});
await new Promise((ok) => files.listen(0, '127.0.0.1', ok));
const browser = await browsers[kind].launch();

let bad = 0;
const check = (what, ok, more = '') => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'}  ${what}${ok || !more ? '' : `: ${typeof more === 'string' ? more : JSON.stringify(more)}`}`); };

// What the printers have loaded, as the hub says it.
const live = (type, color = '101010FF', more = {}) => ({ tray_type: type, tray_color: color, tray_sub_brands: null, remain: 70, ...more });
const ams = (ams_id, tray_id, type, color, extruders = [0]) => ({ ams_id, tray_id, label: '', ams_type: 'AMS', extruders, assignment: null, live: live(type, color) });
const ext = (tray_id, extruders = [0], type = null) => ({ ams_id: 255, tray_id, label: '', ams_type: 'External', extruders, assignment: null, live: live(type) });
const head = (tray_id, type, exists) => ({ ams_id: 255, tray_id, label: '', ams_type: 'Toolhead', extruders: [tray_id], assignment: null, live: live(type, 'D02727FF', { exists }) });
const LOADED = {
  H3C: { nozzle_count: 1, slots: [ams(32, 0, 'PLA', 'D02727FF'), ams(32, 1, 'PA-CF'), ams(32, 2, null), ext(8)] },
  H2C: { nozzle_count: 2, slots: [ams(0, 0, 'PLA', 'D02727FF', [0]), ams(0, 1, null, null, [0]), ams(128, 0, 'PETG', 'FFFFFFFF', [1]), ext(1, [0]), ext(0, [1])] },
  U1: { nozzle_count: 4, tool_map: true, slots: [head(0, 'PLA', true), head(1, null, false), head(2, null, true), head(3, 'PETG', true)] },
  MK4S: { nozzle_count: 1, slots: [{ ...ext(0), live: null, assignment: { material: 'PETG', color: '#F07020' } }] },
};
function stand({ printer, loaded, any, filaments, nozzles }) {
  const H = window.H = { sent: [] };
  const say = (m) => setTimeout(() => window.HandleStudio(m), 20);
  window.wx = { postMessage: (text) => {
    const m = JSON.parse(text);
    if (m.command === 'ready') say({ command: 'start', project: 'Clip', project_only: false, asked: -1, selected: printer, same: [printer],
      hub: { state: 'in', host: 'hub.example', person: 'Casey', desktop: true, known: true, spools: true, settings: true, any_spool: any, may: { queue: true } },
      sliced_for: { model: `Bambu Lab ${printer}`, nozzle: 0.4 }, offers: {}, saved: {},
      plates: [{ plate: 0, number: 1, name: 'Clip', sliced: true, seconds: 8100, grams: 62, picture: '', filaments }] });
    if (m.command === 'upload') return say({ command: 'answer', id: m.id, status: 200, body: { file_id: 9 } });
    if (m.command !== 'api') return;
    const ok = (body) => say({ command: 'answer', id: m.id, status: 200, body });
    if (m.path === '/printers') return ok({ printers: [{ id: 8, name: printer, model: printer, online: true, busy: false, ready: true }] });
    if (/\/loaded$/.test(m.path)) return ok(loaded);
    if (/\/nozzles$/.test(m.path)) return ok({ nozzles: nozzles || [], rack: [] });
    if (m.path === '/desktop/projects') return ok({ projects: [] });
    if (m.path === '/desktop/jobs') { H.sent.push(m.body); return ok({ job_id: 1 }); }
    say({ command: 'answer', id: m.id, status: 404, body: null, why: 'Not there' });
  } };
}
const NYLON = { slot: 1, type: 'PA11-CF', color: '#101010', grams: 62, nozzle: 0, size: 0.4, flow: 'Standard', group: [0] };
async function open(printer, { any = true, loaded = LOADED[printer], filaments = [NYLON], nozzles } = {}) {
  const context = await browser.newContext({ viewport: { width: 1080, height: 720 }, deviceScaleFactor: 1.5 }), page = await context.newPage();
  page.on('pageerror', (e) => check('no error in the page', false, e.message));
  await page.addInitScript(stand, { printer, loaded, any, filaments, nozzles });
  await page.goto(`http://127.0.0.1:${files.address().port}/send.html`);
  await page.locator('button.fil b').first().waitFor();
  await page.waitForTimeout(250);
  const warning = page.locator('#warning'), slot = (label) => page.locator('.pop button.slot', { has: page.locator('b', { hasText: new RegExp(`^${label}$`) }) });
  return { page, slot, go: page.locator('#go'), foot: () => page.locator('#foot').textContent(), ticks: () => page.locator('#warning input').count(),
    said: async () => await warning.isVisible() ? warning.textContent() : '', tiles: () => page.locator('button.fil').evaluateAll((all) => all.map((b) => b.getAttribute('aria-label'))),
    menu: async (type) => { await page.locator('button.fil', { hasText: type }).first().click(); await page.locator('.pop').waitFor(); },
    now: () => page.getByRole('radio', { name: 'Print now' }).click(), send: async () => { await page.locator('#go').click(); await page.waitForTimeout(400); return page.evaluate(() => window.H.sent[0]); },
    shot: (name) => out && page.screenshot({ path: join(out, `${kind}-${name}.png`) }), end: () => context.close() };
}

{ // James's H3C: the printer's screen calls the PA11-CF in it PA-CF
  const t = await open('H3C');
  check('the nearest nylon is picked by itself', (await t.tiles())[0] === 'PA11-CF prints from 2, PA-CF', await t.tiles());
  check('the window says what the printer calls it', (await t.said()) === 'H3C calls the spool in slot 2 PA-CF. The PA11-CF prints from it with the settings it was sliced with.', await t.said());
  check('nothing to tick, and it can go', await t.ticks() === 0 && await t.go.isEnabled());
  await t.shot('nylon');
  const job = await t.send();
  check('the job goes with that spool, settled', job.settled === true && job.spools[0].ams_id === 32 && job.spools[0].tray_id === 1, job);
  await t.end();
}
{ // PLA for it, because somebody wants that
  const t = await open('H3C');
  await t.menu('PA11-CF');
  check('the PLA can be picked', await t.slot('1').getAttribute('aria-disabled') === 'false', await t.slot('1').getAttribute('title'));
  check('an empty slot can not', await t.slot('3').getAttribute('aria-disabled') === 'true' && /No filament loaded/.test(await t.slot('3').getAttribute('title')));
  await t.shot('menu'); await t.slot('1').click();
  check('it is said, with nothing to tick', /in slot 1 PLA/.test(await t.said()) && await t.ticks() === 0 && await t.go.isEnabled(), await t.said());
  await t.shot('pla'); await t.now();
  check('it can print now too', await t.go.isEnabled(), await t.foot());
  check('the job prints from the PLA', (await t.send()).spools[0].tray_id === 0);
  await t.end();
}
{ // nothing near it is loaded
  const t = await open('H2C');
  check('a plate for the queue can go without a pick', await t.go.isEnabled() && await t.ticks() === 0 && /H2C has no PA11-CF loaded\. Pick another spool for it, or the plate waits in the queue until it has\./.test(await t.said()), await t.said());
  await t.now();
  check('a print now asks for one', !await t.go.isEnabled() && /Pick another spool for it under Filament/.test(await t.foot()), await t.foot());
  await t.menu('PA11-CF');
  check('a spool on the other side stays out', await t.slot('HT-A').count() === 0 && await t.slot('Ext-L').count() === 0);
  check('the external spool nobody named can be picked', await t.slot('Ext-R').getAttribute('aria-disabled') === 'false');
  await t.slot('Ext-R').click();
  check('the window says that the printer does not know it', /H2C doesn't know what is in Ext-R/.test(await t.said()) && await t.go.isEnabled(), await t.said());
  check('the job prints from it', (await t.send()).spools[0].ams_id === 255);
  await t.end();
}
{ // two filaments, one picked by hand
  const t = await open('H2C', { filaments: [NYLON, { ...NYLON, slot: 2, type: 'PETG', color: '#FFFFFF', nozzle: 0 }] });
  await t.menu('PA11-CF'); await t.slot('A1').click();
  check('the other one has to be picked as well', !await t.go.isEnabled() && /no PETG.*Pick another spool for it/.test(await t.foot()), await t.foot());
  await t.menu('PETG'); await t.slot('A1').click();
  check('two may share a spool', await t.go.isEnabled(), await t.foot());
  await t.end();
}
{ // toolheads
  const t = await open('U1', { filaments: [{ slot: 1, type: 'PA11-CF', color: '#101010', grams: 62 }] });
  await t.menu('PA11-CF');
  check('an empty toolhead can not be picked', await t.slot('T2').getAttribute('aria-disabled') === 'true');
  check('one with filament that has no name can', await t.slot('T3').getAttribute('aria-disabled') === 'false', await t.slot('T3').getAttribute('title'));
  await t.slot('T1').click();
  check('PLA on toolhead 1', /in T1 PLA/.test(await t.said()) && await t.go.isEnabled(), await t.said());
  check('the job prints on it', (await t.send()).spools[0].tray_id === 0);
  await t.end();
}
{ // a nozzle that doesn't fit is still asked about
  const t = await open('H3C', { nozzles: [{ extruder_index: 0, diameter_mm: 0.6, volume_type: 'Standard', source: 'mqtt' }] });
  check('another nozzle size still needs its tick', await t.ticks() === 1 && !await t.go.isEnabled(), await t.said());
  await t.end();
}
{ // a printer that says nothing about its filament
  const t = await open('MK4S', { filaments: [{ slot: 1, type: 'PA11-CF', color: '#101010', grams: 62 }] });
  check('nothing stops it', await t.go.isEnabled() && await t.ticks() === 0, await t.said());
  await t.now(); check('nor now', await t.go.isEnabled(), await t.foot());
  await t.end();
}
{ // a hub that doesn't take it yet
  const t = await open('H3C', { any: false });
  check('with an older hub the window is as it was', await t.ticks() === 1 && /waits in the queue until it has/.test(await t.said()), await t.said());
  await t.menu('PA11-CF');
  check('and another material can not be picked', await t.slot('1').getAttribute('aria-disabled') === 'true' && await t.slot('2').getAttribute('aria-disabled') === 'true');
  await t.end();
}
await browser.close(); files.close();
console.log(bad ? `${bad} failed` : 'all passed');
process.exit(bad ? 1 : 0);
