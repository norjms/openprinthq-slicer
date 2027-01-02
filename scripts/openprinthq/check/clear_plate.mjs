// Send to hub: "Plate needs clearing" clears the plate where it shows. The page runs in a browser with a made-up hub behind
// it; nothing here reaches a hub or a printer.
//
//   node clear_plate.mjs PLAYWRIGHT_CORE PICTURES [chromium|webkit]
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
const check = (what, ok, more = '') => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'}  ${what}${ok || !more ? '' : `: ${more}`}`); };

// The app's side of the page, with four printers. `set` changes what this hub says.
function stand(set) {
  const H = window.H = { sent: [], closed: 0, waiting: [], recent: [], may: { queue: true, control: true }, lag: 0, ...set };
  const P = H.printers = [
    { id: 6, name: 'P3C', model: 'P3C', online: true, busy: false, ready: false, file: 'Keychain tag set of six.gcode.3mf' },
    { id: 7, name: 'P3C left', model: 'P3C', online: true, busy: true, ready: false, eta_minutes: 59 },
    { id: 8, name: 'P3C right', model: 'P3C', online: true, busy: false, ready: true },
    { id: 5, name: 'H2C', model: 'H2C', online: true, busy: false, ready: false, file: 'Desk caddy' }];
  const reasons = { spaghetti: 'Spaghetti or came loose', adhesion: 'Lifted or warped', layer_shift: 'Layer shift', other: 'Other' };
  const slot = (tray, type, color) => ({ ams_id: 0, tray_id: tray, label: `AMS A slot ${tray + 1}`, ams_type: 'AMS', extruders: [0], fixed: true, source: 'printer', extruder_index: 0, assignment: null, live: { tray_type: type, tray_color: color, tray_sub_brands: type, remain: 70 } });
  const say = (m) => setTimeout(() => window.HandleStudio(m), 20);
  window.wx = { postMessage: (text) => {
    const m = JSON.parse(text);
    if (m.command === 'close_page') H.closed++;
    if (m.command === 'ready') say({ command: 'start', project: 'Phone stand', project_only: false, asked: -1, selected: 'P3C right', same: ['P3C', 'P3C left', 'P3C right'],
      hub: { state: 'in', hub: 'https://hub.example', host: 'hub.example', person: 'Casey', desktop: true, known: true, spools: true, settings: false, may: H.may },
      sliced_for: { model: 'Bambu Lab P3C', nozzle: 0.4 }, offers: {}, saved: {},
      plates: [{ plate: 0, number: 1, name: 'Phone stand', sliced: true, seconds: 8100, grams: 62, picture: '', filaments: [{ slot: 1, type: 'PLA', color: '#2F6FB7', grams: 62, nozzle: 0, size: 0.4, flow: 'Standard', group: [0] }] }] });
    if (m.command !== 'api') return;
    const ok = (body) => say({ command: 'answer', id: m.id, status: 200, body }), no = (status, why) => say({ command: 'answer', id: m.id, status, body: null, why });
    if (m.path === '/printers') return ok({ printers: P.map((p) => ({ ...p })) });
    if (/\/loaded$/.test(m.path)) return ok({ printer_id: 1, nozzle_count: 1, slots: [slot(0, 'PLA', '2F6FB7FF'), slot(1, 'PETG', 'F2F2F2FF')] });
    if (m.path === '/desktop/projects') return ok({ projects: [] });
    if (m.path === '/plate-checks') return H.old ? no(404, 'Not there') : ok({ waiting: H.waiting, recent: H.recent, reasons });
    if (m.method !== 'POST') return no(404, 'Not there');
    H.sent.push({ path: m.path, body: m.body });
    if (H.refuse) return no(H.refuse[0], H.refuse[1]);
    if (H.due) return ok({ ready_set: false, ready_due: H.due });
    const name = m.path.startsWith('/plate-checks') ? H.waiting[0].printer : decodeURIComponent(m.path.split('/')[2]), p = P.find((x) => x.name === name);
    H.waiting = [];
    if (!H.stuck) setTimeout(() => { p.ready = true; }, H.lag);
    ok(m.path.startsWith('/plate-checks') ? { ready_set: true, ready_error: null } : { ok: true });
  } };
}
async function open(set = {}, size = { width: 1080, height: 720 }) {
  const context = await browser.newContext({ viewport: size, deviceScaleFactor: 1.5 }), page = await context.newPage();
  page.on('pageerror', (e) => check('no error in the page', false, e.message));
  await page.addInitScript(stand, set);
  await page.goto(`http://127.0.0.1:${files.address().port}/send.html`);
  await page.locator('#tiles .tile').first().waitFor();
  await page.waitForTimeout(250);
  const pill = (name = 'P3C') => page.getByRole('button', { name: `${name}: Plate needs clearing` });
  return { page, pill, pop: page.locator('.pop'), press: (name) => page.getByRole('button', { name, exact: true }).click(), sent: () => page.evaluate(() => window.H.sent),
    picked: async () => (await page.locator('#tiles .tile.on .name').allTextContents()).join(), shot: (name) => out && page.screenshot({ path: join(out, `${kind}-${name}.png`) }), end: () => context.close() };
}
const CHECK = { id: 7, printer: 'P3C', job_name: 'Keychain tag set of six', job_outcome: 'completed', state: 'waiting' };
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

{ // one press opens, the next clears, and the window keeps what was picked
  const t = await open({ lag: 1500 });
  await t.page.locator('#options input[type=number]').fill('3'); await t.page.locator('#options input[type=number]').blur();
  await t.pill().click(); await t.pop.getByText('Take it off the plate first').waitFor(); await t.shot('open');
  check('the press says what was printed', (await t.pop.textContent()).includes('Keychain tag set of six is finished.'));
  check('it does not pick the printer', await t.picked() === 'P3C right', await t.picked());
  check('nothing is sent before the second press', (await t.sent()).length === 0);
  await t.press('Plate is clear'); await t.pop.waitFor({ state: 'detached' });
  check('it marks the plate clear on the hub', same(await t.sent(), [{ path: '/printers/P3C/command', body: { command: 'set_ready' } }]), JSON.stringify(await t.sent()));
  check('the printer then shows as free', await t.page.locator('#tiles .pill.good').count() === 2);
  check('the window stays as it was', await t.page.locator('#options input[type=number]').inputValue() === '3' && await t.picked() === 'P3C right' && await t.page.evaluate(() => window.H.closed) === 0);
  await t.shot('cleared');
  await t.page.locator('#tiles .tile', { hasText: 'P3C left' }).click({ position: { x: 8, y: 80 } });
  check('a press beside the words picks the printer', await t.picked() === 'P3C left', await t.picked());
  await t.end();
}
{ // the keyboard
  const t = await open();
  await t.pill().focus(); await t.page.keyboard.press('Enter'); await t.pop.getByText('Take it off').waitFor();
  await t.page.keyboard.press('Escape'); await t.pop.waitFor({ state: 'detached' });
  check('Escape closes only the small window', await t.page.evaluate(() => window.H.closed) === 0 && (await t.sent()).length === 0);
  await t.page.getByRole('button', { name: 'P3C', exact: true }).focus(); await t.page.keyboard.press('Enter');
  check('the printer is picked with the keyboard', await t.picked() === 'P3C');
  await t.end();
}
{ // a printer that can't take the plate
  const t = await open();
  await t.page.locator('#others summary').click(); await t.pill('H2C').click(); await t.press('Plate is clear'); await t.pop.waitFor({ state: 'detached' });
  check("one under Can't take this plate clears too", same((await t.sent()).map((x) => x.path), ['/printers/H2C/command']));
  await t.end();
}
{ // the hub's plate check is open
  let t = await open({ waiting: [CHECK] });
  await t.pill().click(); await t.press('Print is good, plate is clear'); await t.pop.waitFor({ state: 'detached' });
  check('a good print answers the plate check', same(await t.sent(), [{ path: '/plate-checks/7/pass', body: { set_ready: true } }]));
  await t.end();
  t = await open({ waiting: [CHECK] });
  await t.pill().click(); await t.press('Print failed'); await t.pop.getByText('What went wrong?').waitFor(); await t.shot('failed'); await t.press('Layer shift'); await t.pop.waitFor({ state: 'detached' });
  check('a failed print answers it with the reason', same(await t.sent(), [{ path: '/plate-checks/7/fail', body: { reason: 'layer_shift', set_ready: true } }]));
  await t.end();
  t = await open({ waiting: [CHECK], due: new Date(Date.now() + 3 * 60e3).toISOString() });
  await t.pill().click(); await t.press('Print is good, plate is clear'); await t.pop.getByText('takes its next job from').waitFor(); await t.shot('later');
  check('a printer that starts later says when', true);
  await t.end();
}
{ // somebody was faster
  let t = await open();
  await t.page.evaluate(() => { window.H.printers[0].ready = true; });
  await t.pill().click(); await t.pop.waitFor({ state: 'detached' });
  check('cleared elsewhere: the press finds it clear', (await t.sent()).length === 0 && await t.pill().count() === 0);
  await t.end();
  t = await open({ waiting: [CHECK], refuse: [409, 'this plate check is already passed'] });
  await t.pill().click(); await t.pop.getByText('Take it off').waitFor(); await t.page.evaluate(() => { window.H.printers[0].ready = true; });
  await t.press('Print is good, plate is clear'); await t.pop.waitFor({ state: 'detached' });
  check('answered elsewhere at the same moment: no error', await t.pill().count() === 0);
  await t.end();
  t = await open();
  await t.page.evaluate(() => { window.H.printers[0].ready = true; });
  await t.pill().waitFor({ state: 'detached', timeout: 12000 });
  check('a window that stays open follows by itself', (await t.sent()).length === 0);
  await t.end();
}
{ // no permission, a refusal, a printer that doesn't follow, an older hub
  let t = await open({ may: { queue: true, control: false } });
  check('without permission the words are no button', await t.pill().count() === 0 && await t.page.locator('#tiles span.pill', { hasText: 'Plate needs clearing' }).count() === 1);
  await t.shot('plain'); await t.end();
  t = await open({ refuse: [403, "Your account can't control printers."] });
  await t.pill().click(); await t.press('Plate is clear');
  check('a refusal is said where it was pressed', (await t.page.getByRole('alert').textContent()) === "Your account can't control printers." && await t.page.getByRole('button', { name: 'Plate is clear', exact: true }).isEnabled());
  await t.shot('refused'); await t.end();
  t = await open({ stuck: true });
  await t.pill().click(); await t.press('Plate is clear'); await t.pop.getByText("still says that its plate isn't clear").waitFor({ timeout: 9000 });
  check('a printer that still says it is full is named', true);
  await t.shot('stuck'); await t.end();
  t = await open({ old: true });
  await t.pill().click(); await t.press('Plate is clear'); await t.pop.waitFor({ state: 'detached' });
  check('a hub without plate checks clears too', same((await t.sent()).map((x) => x.path), ['/printers/P3C/command']));
  await t.end();
}
{ // the spool's window still works, and the two don't stay open together
  const t = await open({}, { width: 860, height: 600 });
  await t.pill().click(); await t.pop.getByText('Take it off').waitFor();
  const box = await t.pop.boundingBox();
  check('it fits in the smallest window', box.x >= 0 && box.y >= 0 && box.x + box.width <= 860 && box.y + box.height <= 600, JSON.stringify(box));
  await t.shot('small');
  await t.page.locator('button.fil').first().dispatchEvent('click'); await t.page.locator('.pop .slot').first().waitFor();
  check('one small window at a time', await t.pop.count() === 1);
  await t.end();
}
await browser.close(); files.close();
console.log(bad ? `${bad} failed` : 'all passed');
process.exit(bad ? 1 : 0);
