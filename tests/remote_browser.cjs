'use strict';

// Runs against an intercepted local fixture. Every request outside the fixture is blocked.
const assert = require('node:assert/strict');
const { generateKeyPairSync, sign, verify } = require('node:crypto');
const { readFileSync } = require('node:fs');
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
    let epoch = 'station-start', revision = 'queue-a', seq = 0, revoked = false;
    const assets = path.resolve(__dirname, '../resources/remote');
    await context.route('**/*', async (route) => {
      const url = new URL(route.request().url());
      if (url.origin !== origin) return route.abort();
      if (url.pathname === '/') {
        const scripts = url.searchParams.has('seed') ? '' :
          '<script defer src="/eter-crypto.js"></script><script defer src="/connection.js"></script><script defer src="/app.js"></script>';
        return route.fulfill({ contentType: 'text/html; charset=utf-8', body: `<meta charset="utf-8"><meta name="viewport" content="width=device-width"><div id="app"></div>${scripts}` });
      }
      if (['/eter-crypto.js', '/connection.js', '/app.js'].includes(url.pathname))
        return route.fulfill({ contentType: 'text/javascript', body: readFileSync(path.join(assets, url.pathname.slice(1))) });
      if (url.pathname === '/api/state') {
        if (revoked) return route.fulfill({ status: 403, json: { error: 'device' } });
        const headers = route.request().headers();
        const challenge = headers['x-eter-challenge'];
        assert.equal(Buffer.from(challenge, 'base64url').length, 16);
        assert(verify(null, Buffer.from(`ETR1 read\n${id}\n${headers['x-eter-ts']}\n${challenge}`),
          device.publicKey, Buffer.from(headers['x-eter-sig'], 'base64url')));
        const payload = JSON.stringify({ v: 1, epoch, seq: ++seq, revision, challenge, ts: Date.now(), live: true,
          devices: { [id]: { rights: ['view', 'live'] } }, engineering: { playing: true, encodersConnected: 1, encodersActive: 1 },
          now: { title: 'Synthetic recording', durMs: 60000, posMs: 8000 } });
        return route.fulfill({ json: { payload, sig: sign(null, Buffer.from('ETR1 state\n' + payload), station.privateKey).toString('base64url') } });
      }
      if (url.pathname === '/api/cmd') {
        const { payload, sig } = route.request().postDataJSON();
        assert(verify(null, Buffer.from('ETR1 cmd\n' + payload), device.publicKey, Buffer.from(sig, 'base64url')));
        requests.push(JSON.parse(payload));
        return route.abort('connectionreset'); // Execution is deliberately uncertain; the browser must never retry the command.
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
    await page.getByText('Public reception', { exact: true }).waitFor();
    await enabled.click();
    await page.getByText('Outcome unknown', { exact: true }).waitFor();
    assert.equal(requests.length, 1);
    assert.equal(requests[0].cmd, 'next');
    assert.equal(requests[0].args._snapshot.revision, 'queue-a');

    await context.setOffline(true);
    await page.locator('.nextbtn:disabled').waitFor();
    epoch = 'station-restarted';
    seq = 0;
    revision = 'queue-b';
    await context.setOffline(false);
    await enabled.waitFor();
    assert.equal(requests.length, 1);
    await page.reload();
    await enabled.waitFor();
    assert.equal(requests.length, 1);

    revoked = true;
    await page.locator('.nextbtn:disabled').waitFor();
    await page.getByText('Synthetic recording', { exact: true }).waitFor({ state: 'detached' });
    assert.deepEqual(errors, []);
    console.log('Chromium: signed sync, unknown outcome, offline recovery, restart, refresh and revocation passed');
  } finally {
    await browser.close();
  }
})().catch((error) => { console.error(error); process.exitCode = 1; });
