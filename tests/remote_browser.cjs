'use strict';

// Runs against an intercepted local fixture. Every request outside the fixture is blocked.
const assert = require('node:assert/strict');
const { generateKeyPairSync, sign, verify } = require('node:crypto');
const { readFileSync, mkdirSync, writeFileSync } = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');

(async () => {
  const origin = 'http://eter-fixture.test';
  const station = generateKeyPairSync('ed25519');
  const device = generateKeyPairSync('ed25519');
  const id = 'browser-fixture';
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM_PATH || '/usr/bin/chromium' });
  try {
    const context = await browser.newContext({ locale: 'en-US', viewport: { width: 390, height: 800 } });
    const page = await context.newPage();
    page.setDefaultTimeout(9000);
    const errors = [], requests = [];
    page.on('pageerror', (error) => errors.push(error.message));
    let epoch = 'station-start', revision = 'queue-a', seq = 0, revoked = false, paused = false, seek = 33000;
    let active = 1, changedLog = false, modeKind = 1, live = true, workspace = null, acks = [];
    const versionId = 'ad7a88cd-ec3b-46dc-86ee-89e38ed51ed4', proposal = 'cfbc312f-ac3d-4e91-b414-6e0dc98e8a55';
    const expected = '1'.repeat(64);
    const version = { id: versionId, created: 1797811200, description: 'Synthetic saved revision', source: 'operator', author: 'Fixture', pinned: true };
    page.on('dialog', (dialog) => dialog.accept());
    const assets = path.resolve(__dirname, '../resources/remote');
    await context.route('**/*', async (route) => {
      const url = new URL(route.request().url());
      if (url.origin !== origin) return route.abort();
      if (url.pathname === '/') {
        const scripts = url.searchParams.has('seed') ? '' :
          '<link rel="stylesheet" href="/app.css"><script defer src="/eter-crypto.js"></script><script defer src="/connection.js"></script><script defer src="/app.js"></script>';
        return route.fulfill({ contentType: 'text/html; charset=utf-8', body: `<meta charset="utf-8"><meta name="viewport" content="width=device-width"><div id="app"></div>${scripts}` });
      }
      if (['/eter-crypto.js', '/connection.js', '/app.js'].includes(url.pathname))
        return route.fulfill({ contentType: 'text/javascript', body: readFileSync(path.join(assets, url.pathname.slice(1))) });
      if (url.pathname === '/app.css') return route.fulfill({ contentType: 'text/css', body: readFileSync(path.join(assets, 'app.css')) });
      if (url.pathname === '/api/state') {
        if (revoked) return route.fulfill({ status: 403, json: { error: 'device' } });
        const headers = route.request().headers();
        const challenge = headers['x-eter-challenge'];
        assert.equal(Buffer.from(challenge, 'base64url').length, 16);
        assert(verify(null, Buffer.from(`ETR1 read\n${id}\n${headers['x-eter-ts']}\n${challenge}`),
          device.publicKey, Buffer.from(headers['x-eter-sig'], 'base64url')));
        const now = Date.now();
        const primary = { id: active, player: 'A', title: active === 1 ? 'Synthetic recording' : 'After the hour',
          artist: 'Studio fixture', posMs: paused ? seek : 15000, durMs: 245000, cueMs: 500, fileDurMs: 246000,
          playing: !paused, left: .63, right: .49, protected: true,
          peaks: Array.from({ length: 96 }, (_, i) => 18 + (13 * i * i + 27 * i) % 78) };
        const secondary = { id: 2, player: 'B', title: 'Nighttime relay', artist: 'Studio fixture', durMs: 211000,
          posMs: 0, playing: false, transitionMs: 200000 };
        const names = ['Nighttime relay', 'Studio identification', 'Acoustic archive', 'Regional forecast',
          'Recorded interview', 'Instrumental break', 'Archive selection', 'Local bulletin'];
        const playlist = Array.from({ length: 42 }, (_, i) => ({
          id: i + 1, title: i === 0 ? 'Synthetic recording' : changedLog && i === 15 ? 'Updated title' : names[(i - 1) % names.length],
          artist: i % 3 ? 'Studio fixture' : '', start: `${i < 12 ? '19' : '20'}:${String(i * 2 % 60).padStart(2, '0')}:00`,
          hour: i < 12 ? 2026122019 : 2026122020, lenMs: i === 2 ? 24000 : 200000 + i * 375,
          st: i === 0 ? 'playing' : i === 1 ? 'cued' : 'pending', editable: i > 2, player: i < 2 ? 'AB'[i] : '',
          fixed: i === 2 ? '19:59:50' : '', protected: i === 0, color: i % 4 === 2 ? '#43bd82' : '#559be0',
          cat: i % 4 === 2 ? 'Station IDs' : 'Archive',
        }));
        const payload = JSON.stringify({ v: 1, epoch, seq: ++seq, revision, challenge, ts: now, sampleTs: now,
          studioTime: now, studioOffset: -18000, station: 'WMRN · Test studio', live, auto: modeKind !== 0, modeKind, stationNextKey: 'Right Ctrl', workspace, acks,
          activeDeck: 'A', standbyDeck: 'B', decks: [primary, secondary], now: primary, playlist,
          markerAt: now + 154000, markerVarianceMs: -13500, hourVarianceMs: 23300,
          carts: [{ id: 1, name: 'Studio cartwall', cartSlots: ['Station ID', 'Archive disclaimer', 'Program opener',
            'Program closer', 'Community promo', 'News intro', 'Weather intro', 'Station sweep'].map((label, s) =>
            ({ label, s, color: s % 2 ? '#45d483' : '#e4aa34' })) }],
          devices: { [id]: { rights: ['view', 'live', 'stop', 'playlist'] } },
          engineering: { playing: !paused, encodersConnected: 1, encodersActive: 1 },
          preflight: { count: 1, minutes: 60, scan: now - 42000, issues: [{ severity: 'Critical', message: 'Marker conflict',
            title: 'Studio identification', hour: 2026122020, action: 'Review the fixed marker.', acknowledged: now - 20000 }] },
        });
        return route.fulfill({ json: { payload, sig: sign(null, Buffer.from('ETR1 state\n' + payload), station.privateKey).toString('base64url') } });
      }
      if (url.pathname === '/api/cmd') {
        const { payload, sig } = route.request().postDataJSON();
        assert(verify(null, Buffer.from('ETR1 cmd\n' + payload), device.publicKey, Buffer.from(sig, 'base64url')));
        const command = JSON.parse(payload);
        requests.push(command);
        const { cmd, args } = command;
        if (cmd === 'next') return route.abort('connectionreset');
        if (cmd === 'mode') modeKind = args.kind;
        const hour = args.hour;
        const data = cmd === 'version-list' ? { hour, versions: [version] } :
          cmd === 'version-compare' ? { hour, target: version, base: args.base, canRestore: true, expected, changeCount: 1, beforeMs: 20000,
            afterMs: 35000, changes: [{ before: 0, after: 1, title: 'Recovered fixture ID' }] } :
          cmd === 'correction-preview' ? { hour, proposal, safe: true, findings: [], windows: [{ boundary: 'Hour end', beforeMs: 3490000,
            afterMs: 3570000, beforeGapMs: 110000, afterGapMs: 30000, fill: ['Fixture filler'], park: [] }] } :
          cmd === 'report-hour' ? { hour, count: 1, csv: 'title,status\r\nFixture report,Interrupted\r\n',
            events: [{ title: 'Fixture report', status: 'Interrupted', started: '2026-12-20T19:00:00-05:00' }] } :
          cmd === 'schedule-hour' ? { hour, count: 1, generated: true,
            rows: [{ title: 'Future schedule fixture', category: 'Archive', fixed: 2700, durationMs: 40000 }] } : null;
        if (data) workspace = { seq: command.seq, kind: cmd, ok: true, data };
        if (cmd === 'version-restore') {
          assert.equal(args.target, versionId);
          assert.equal(args.expected, expected);
          revision = 'version-restored';
          workspace = null;
        }
        if (cmd === 'correction-apply') {
          assert.equal(args.proposal, proposal);
          revision = 'correction-applied';
          workspace = null;
        }
        acks = [{ dev: id, seq: command.seq, ok: true }];
        return route.fulfill({ json: { received: true } });
      }
      return route.fulfill({ status: 404, body: '' });
    });

    await page.goto(`${origin}/?seed=1`);
    await page.evaluate(({ id, sk, epub }) => new Promise((resolve, reject) => {
      const request = indexedDB.open('eter-remote', 1);
      request.onerror = () => reject(request.error);
      request.onupgradeneeded = () => request.result.createObjectStore('kv');
      request.onsuccess = () => {
        const tx = request.result.transaction('kv', 'readwrite');
        tx.objectStore('kv').put({ id, name: 'Fixture', sk: Uint8Array.from(sk), epub }, 'device');
        tx.oncomplete = () => { request.result.close(); resolve(); };
        tx.onabort = () => reject(tx.error);
      };
    }), { id, sk: Array.from(Buffer.from(device.privateKey.export({ format: 'jwk' }).d, 'base64url')),
      epub: station.publicKey.export({ format: 'jwk' }).x });
    await page.goto(origin);
    const enabled = page.locator('.nextbtn:enabled');
    await enabled.waitFor().catch(async (error) => { throw new Error((await page.locator('body').innerText()) + '\n' + errors.join('\n'), { cause: error }); });
    await page.locator('#engineering summary').click();
    await page.getByText('Public reception', { exact: true }).waitFor();
    await page.getByText('Critical · Marker conflict', { exact: true }).waitFor();
    await page.locator('#engineering summary').click();
    await page.waitForFunction(() => !!document.querySelector('.studio-clock time').dateTime);
    assert.equal(await page.locator('.deck-track canvas').count(), 1);
    const measurements = {};
    for (const [name, width, height] of [
      ['desktop-1920x1080', 1920, 1080], ['desktop-1366x768', 1366, 768], ['desktop-reference', 1440, 930],
      ['tablet-portrait', 810, 1080], ['tablet-landscape', 1080, 810],
      ['phone-portrait', 428, 926], ['phone-landscape', 926, 428],
      ['desktop-125-percent', 1093, 614], ['desktop-150-percent', 910, 512],
    ]) {
      await page.setViewportSize({ width, height });
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), `Overflow at ${width}`);
      await page.getByRole('button', { name: 'Live Assist', exact: true }).waitFor();
      const fit = await page.locator('.transport').evaluate((element) => {
        const buttons = [...element.querySelectorAll('button')];
        return buttons.every((b, i) => {
          const area = b.getBoundingClientRect();
          return area.left >= 0 && area.right <= innerWidth && b.scrollWidth <= b.clientWidth + 2 &&
            !buttons.slice(i + 1).some((other) => {
              const rect = other.getBoundingClientRect();
              return area.left < rect.right - 1 && rect.left < area.right - 1 &&
                area.top < rect.bottom - 1 && rect.top < area.bottom - 1;
            });
        });
      });
      assert(fit, `Transport labels must fit without overlap at ${width}`);
      const rect = await page.locator('.nextbtn').boundingBox();
      measurements[name] = { width: rect.width, height: rect.height };
      if (name.startsWith('phone')) assert(rect.height >= 44);
      if (process.env.ETER_SCREENSHOTS && !name.endsWith('percent')) {
        mkdirSync(process.env.ETER_SCREENSHOTS, { recursive: true });
        await page.evaluate(() => window.scrollTo(0, 0));
        await page.screenshot({ path: path.join(process.env.ETER_SCREENSHOTS, `remote-${name}.png`) });
        if (name === 'desktop-1920x1080' || name === 'phone-portrait')
          await page.locator('.transport').screenshot({ path: path.join(process.env.ETER_SCREENSHOTS,
            name.startsWith('phone') ? 'transport-mobile.png' : 'transport-desktop.png') });
        if (name === 'desktop-1920x1080')
          await page.locator('.transport-modes').screenshot({ path: path.join(process.env.ETER_SCREENSHOTS, 'mode-selector.png') });
      }
    }
    if (process.env.ETER_SCREENSHOTS)
      writeFileSync(path.join(process.env.ETER_SCREENSHOTS, 'transport-measurements.json'), JSON.stringify(measurements, null, 2));
    await page.setViewportSize({ width: 1440, height: 930 });
    for (const [label, kind] of [['Manual', 0], ['Auto', 2], ['Live Assist', 1]]) {
      const button = page.getByRole('button', { name: label, exact: true });
      await button.click();
      await page.waitForFunction((name) => [...document.querySelectorAll('.transport .seg button')]
        .some((b) => b.textContent === name && b.getAttribute('aria-pressed') === 'true'), label);
      assert.equal(requests.at(-1).args.kind, kind);
    }
    live = false;
    await page.locator('.nextbtn:disabled').waitFor();
    assert(await page.getByRole('button', { name: 'Live Assist', exact: true }).isDisabled());
    live = true;
    await enabled.waitFor();
    const stop = page.locator('.transport > button.danger');
    await stop.click();
    const stopConfirmation = page.getByRole('alertdialog');
    await stopConfirmation.getByRole('button', { name: 'Cancel', exact: true }).click();
    assert.equal(requests.filter((r) => r.cmd === 'stop').length, 0);
    await stop.click();
    await stopConfirmation.locator('.danger-solid').click();
    await page.waitForFunction(() => !document.querySelector(".transport > button.danger").disabled);
    assert.equal(requests.filter((r) => r.cmd === 'stop').length, 1);

    await page.locator('#scheduler summary').click();
    await page.getByRole('button', { name: 'View schedule', exact: true }).click();
    await page.getByText('Future schedule fixture', { exact: true }).waitFor();
    await page.getByRole('button', { name: 'As-played report', exact: true }).click();
    await page.getByText('Fixture report', { exact: true }).waitFor();
    const download = page.waitForEvent('download');
    await page.getByRole('button', { name: 'CSV', exact: true }).click();
    assert.match(readFileSync(await (await download).path(), 'utf8'), /Fixture report,Interrupted/);
    await page.getByRole('button', { name: 'Revision history', exact: true }).click();
    await page.getByRole('button', { name: 'Compare', exact: true }).click();
    await page.getByText('Recovered fixture ID', { exact: true }).waitFor();
    revision = 'local-edit';
    await page.waitForFunction(() => [...document.querySelectorAll('.worksheet button')]
      .some((b) => b.textContent === 'Restore revision' && b.disabled));
    assert.equal(requests.filter((r) => r.cmd === 'version-restore').length, 0);
    await page.getByRole('button', { name: 'Compare', exact: true }).click();
    await page.getByRole('button', { name: 'Restore revision', exact: true }).click();
    await page.getByRole('button', { name: 'Correction preview', exact: true }).click();
    await page.getByText('+ Fixture filler', { exact: true }).waitFor();
    await page.getByRole('button', { name: 'Apply correction', exact: true }).click();
    await page.getByRole('button', { name: 'Apply correction', exact: true }).waitFor({ state: 'detached' });
    assert.equal(requests.filter((r) => r.cmd === 'correction-apply').length, 1);
    await page.locator('#scheduler summary').click();
    await page.getByRole('checkbox', { name: 'Follow playback' }).uncheck();
    const list = page.locator('.pl');
    const before = await list.evaluate((node) => { node.scrollTop = 480; return node.scrollTop; });
    changedLog = true;
    await page.getByText('Updated title', { exact: true }).waitFor({ state: 'attached' });
    assert.equal(await list.evaluate((node) => node.scrollTop), before);
    const row = page.locator('[data-row="16"]');
    await row.focus();
    await page.keyboard.press('Space');
    await page.getByRole('button', { name: 'Park', exact: true }).waitFor();
    assert.equal(requests.filter((r) => r.cmd === 'next').length, 0);
    await page.keyboard.press('Escape');
    paused = true;
    const read = page.locator('.deck-A .deck-times .num').first();
    await page.waitForFunction(() => document.querySelector('.deck-A .deck-times .num').textContent === '0:33');
    await page.waitForTimeout(1100);
    assert.equal(await read.textContent(), '0:33');
    seek = 51000;
    await page.waitForFunction(() => document.querySelector('.deck-A .deck-times .num').textContent === '0:51');
    paused = false;
    active = 3;
    await page.locator('.deck-A .deck-title').getByText('After the hour').waitFor();
    await enabled.click();
    await page.locator('.transport-notice').getByText('Outcome unknown', { exact: true }).waitFor();
    assert.equal(requests.filter((r) => r.cmd === 'next').length, 1);
    assert.equal(requests.at(-1).args._snapshot.revision, 'correction-applied');

    await context.setOffline(true);
    await page.locator('.nextbtn:disabled').waitFor();
    assert.equal(await page.locator('.deck-A .deck-times .num').first().textContent(), '—');
    epoch = 'station-restarted';
    seq = 0;
    revision = 'queue-b';
    await context.setOffline(false);
    await enabled.waitFor();
    assert.equal(requests.filter((r) => r.cmd === 'next').length, 1);
    await page.reload();
    await enabled.waitFor();
    assert.equal(requests.filter((r) => r.cmd === 'next').length, 1);

    revoked = true;
    await page.locator('.nextbtn:disabled').waitFor();
    await page.locator('.deck-A .deck-title').getByText('After the hour').waitFor({ state: 'detached' });
    assert.deepEqual(errors, []);
    console.log('Chromium: transport sizes, modes, revisions, correction, scheduler, reports, keyboard, pause, seek, reconnect and revocation passed');
  } finally {
    await browser.close();
  }
})().catch((error) => { console.error(error); process.exitCode = 1; });
