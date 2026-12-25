// Éter voice tracking: keeps the page on the device, so that it opens without a connection too. The data and the sound are
// kept by the page itself (IndexedDB); requests to /api/ are never touched.
'use strict';
const CACHE = 'eter-vt';
// The page that installs this was itself loaded without it, so what it needs is fetched here once.
self.addEventListener('install', (e) => e.waitUntil((async () => {
  const cache = await caches.open(CACHE), r = await fetch('/vt'), html = await r.clone().text();
  await cache.put('/vt', r);
  await cache.addAll([...html.matchAll(/(?:href|src)="([^"]+)"/g)].map((m) => m[1]).concat('/mic-worklet.js'));
  await self.skipWaiting();
})()));
self.addEventListener('activate', (e) => e.waitUntil(self.clients.claim()));
self.addEventListener('fetch', (e) => {
  const u = new URL(e.request.url);
  if (e.request.method !== 'GET' || u.origin !== location.origin || u.pathname.startsWith('/api/')) return;
  e.respondWith((async () => {
    const cache = await caches.open(CACHE);
    try {
      const r = await fetch(e.request);
      if (r.ok) {
        for (const k of await cache.keys()) if (new URL(k.url).pathname === u.pathname) await cache.delete(k);
        await cache.put(e.request, r.clone());
      }
      return r;
    } catch (err) {
      const r = await cache.match(e.request, { ignoreSearch: true });
      if (r) return r;
      throw err;
    }
  })());
});
