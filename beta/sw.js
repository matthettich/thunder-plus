// ...Thunder Plus offline support. The app page is fetched fresh when online (so updates show up)
// and served from the cache when offline.
const CACHE = 'thunderbeta-v925';
const FILES = ['./', './index.html', './manifest.webmanifest?v=9', './master-worklet.js?v=9', './core/seq-core.js?v=925-1nmtlhe', './core/patch-macro.js?v=2','./pump/pump-meta.js?v=9', './pump/pump.wasm?v=14', './pump/synth/pump-synth-meta.js?v=7', './pump/synth/pump-synth-engine.js?v=14', './chiplive/chip-live-worklet.js?v=925', './pump/synth/pump-synth-worklet.js?v=20', './pump/synth/pump-synth.wasm?v=13', './pump/ui/kit.js?v=14', './pump/ui/eq.js?v=2', './pump/ui/comp.js?v=1', './pump/ui/limit.js?v=1', './pump/ui/meter.js?v=1', './pump/ui/multiband.js?v=1', './pump/ui/calm.js?v=1', './pump/ui/tone.js?v=1', './pump/ui/band.js?v=1', './pump/ui/wide.js?v=1', './pump/ui/heat.js?v=1', './pump/ui/master.js?v=5', './pump/ui/gate.js?v=1', './pump/ui/tune.js?v=2', './pump/ui/chop.js?v=1', '../sounds/ELECTRO.thunder?v=2', '../sounds/BETA-TESTING-ELECTRO.thunder?v=1', './icons/plus-icon-192.png?v=3', './icons/plus-icon-512.png?v=3', './icons/plus-icon-maskable-512.png?v=2', './icons/plus-apple-touch-icon.png?v=2',
  './fonts/Jost-400.woff', './fonts/Jost-500.woff', './fonts/Jost-600.woff', './fonts/Jost-700.woff', './fonts/JetBrainsMono-400.woff2', './fonts/JetBrainsMono-700.woff2', './fonts/ShareTechMono-400.woff',
  './waves/index.html', './waves/waves-worklet.js?v=60', './waves/dsp/thunder-dsp.wasm', './waves/dsp/tfx.wasm', './waves/fonts/Jost-400.woff', './waves/fonts/Jost-500.woff', './waves/fonts/Jost-600.woff', './waves/fonts/Jost-700.woff',
  './chains/index.html', './chains/macro-ui.js?v=5', './chains/chains-worklet.js?v=69', './chains/dsp/tfx.wasm', './chains/fonts/Jost-400.woff', './chains/fonts/Jost-500.woff', './chains/fonts/Jost-600.woff', './chains/fonts/Jost-700.woff'];
// LXR ENGINES: lxr/ is optional (GPL code that can be left out), so its files are cached when they are there and a
// missing folder never stops the rest from installing.
const OPTIONAL = ['./lxr/lxr-engine.js?v=3', './core/pump-drums.js?v=1', './lxr/lxr.wasm?v=1', './nuked-opl3/nuked-opl3.wasm?v=1', './nuked-opn2/nuked-opn2.wasm?v=1', './nuked-opm/nuked-opm.wasm?v=1', './ymfm/ymfm.wasm?v=1', './fm-import/fm-import.js?v=1', './thunder-core-client.js?v=60', './chains/icons/icon-192.png', './waves/icons/icon-192.png', './chains/manifest.webmanifest', './waves/manifest.webmanifest'];   // review P3-5: the chains/waves pages' own icon and manifest, offline
// cache:'reload': a new cache fills from the server, not from the HTTP cache (GitHub Pages serves 10-minute max-age), so a
// rebuilt wasm or worklet can't be precached stale next to a new page.
// ONE FILE AT A TIME (review P1-3): addAll failed the whole install on one 404 or blip, so the old worker stayed on forever. A
// file that fails is taken from the previous cache when it has the same URL (activate deletes that cache), and logged.
self.addEventListener('install', e => { e.waitUntil(caches.open(CACHE).then(c => Promise.all(FILES.map(f => c.add(new Request(f, {cache:'reload'}))
  .catch(err => caches.match(f).then(old => { if (old) return c.put(f, old); console.warn('[sw] could not precache ' + f, err); }))))
  .then(() => Promise.all(OPTIONAL.map(f => c.add(new Request(f, {cache:'reload'})).catch(() => {})))))); self.skipWaiting(); });
self.addEventListener('activate', e => { e.waitUntil(caches.keys().then(keys => Promise.all(keys.filter(k => k !== CACHE && k.startsWith('thunderbeta-')).map(k => caches.delete(k))))); self.clients.claim(); });
self.addEventListener('fetch', e => {
  const req = e.request;
  const url = new URL(req.url);
  // SHARE TARGET: another app (Gmail, Files) shares a project with this app. Leave the file where the page
  // can pick it up, then send the app back to itself. The cache name does NOT start with "thunderplus-",
  // so the activate clean-up below never deletes a project that is waiting to be opened.
  if (req.method === 'POST' && /\/share-target\/?$/.test(url.pathname)){
    e.respondWith((async () => {
      let got = false;
      try {
        const form = await req.formData();
        const f = form.getAll('project').find(x => x && typeof x !== 'string' && x.size > 0);
        if (f){
          const c = await caches.open('thunder-share');
          await c.put(new URL('__thunder-share-project', self.registration.scope).href,
            new Response(f, {headers:{'content-type': f.type || 'application/octet-stream', 'x-name': encodeURIComponent(f.name)}}));
          got = true;
        }
      } catch(err){}
      return Response.redirect(new URL(got ? './?shared=1' : './?shared=0', self.registration.scope).href, 303);
    })());
    return;
  }
  if (req.method !== 'GET') return;
  // GOOGLE DRIVE (build 668): sign-in and Drive API calls go straight to the network: never answered from or stored in the cache.
  if (url.host === 'accounts.google.com' || url.host === 'www.googleapis.com' || url.host === 'apis.google.com' || url.host.endsWith('.googleusercontent.com')) return;
  const isPage = req.mode === 'navigate' || url.pathname.endsWith('/index.html');
  if (isPage){
    // no-cache: always ask the server (a quick check when nothing changed), so a reload never shows an old copy.
    // ONE CACHE KEY per page (the navigation's query string is dropped: ./?shared=1, ?utm_… each stored another multi-MB copy), and no redirected
    // or partial response is stored (a redirected one served for a navigation fails offline). The write is held open with waitUntil.
    const key = url.origin + url.pathname;   // (the path alone: beta/ and stable/ pages under this scope keep their own entries)
    e.respondWith(fetch(req.url, {cache:'no-cache', credentials:'same-origin'}).then(res => { if (res.status === 200 && !res.redirected){ const copy = res.clone(); e.waitUntil(caches.open(CACHE).then(c => c.put(key, copy)).catch(() => {})); } return res; })
      .catch(() => caches.match(key).then(hit => hit || caches.match(req, {ignoreSearch:true}))));   // (review P3-7: offline, ./?shared=1 is the precached ./)
    return;
  }
  // Everything else (icons, fonts): cache first, then the network.
  e.respondWith(caches.match(req).then(hit => hit || fetch(req).then(res => {
    // (SoundFonts in sounds/ are kept in IndexedDB by the app, so they aren't copied into this cache as well.)
    if (res.status === 200 && !url.pathname.includes('/sounds/') && (url.origin === location.origin || /fonts\.(googleapis|gstatic)\.com/.test(url.host))){ const copy = res.clone(); e.waitUntil(caches.open(CACHE).then(c => c.put(req, copy)).catch(() => {})); }   // 200 only: Cache.put rejects a 206
    return res;
  })));
});
