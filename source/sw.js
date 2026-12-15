// Keeps the app available offline and lets it use every core.
const C="pfs-v2",FILES=["./","index.html","manifest.webmanifest","icon-192.png","icon-512.png"];
self.addEventListener("install",e=>{self.skipWaiting();e.waitUntil(caches.open(C).then(c=>c.addAll(FILES)))});
self.addEventListener("activate",e=>e.waitUntil(Promise.all([self.clients.claim(),caches.keys().then(k=>Promise.all(k.filter(x=>x!=C).map(x=>caches.delete(x))))])));
function iso(r){if(!r||r.status===0)return r;const h=new Headers(r.headers);h.set("Cross-Origin-Opener-Policy","same-origin");h.set("Cross-Origin-Embedder-Policy","require-corp");h.set("Cross-Origin-Resource-Policy","same-origin");return new Response(r.body,{status:r.status,statusText:r.statusText,headers:h})}
self.addEventListener("fetch",e=>{if(e.request.method!="GET")return;
 // always ask the server whether a newer copy exists, so an update shows on the first reload and not ten minutes later
 const req=e.request.mode=="navigate"?new Request(e.request.url,{cache:"no-cache"}):new Request(e.request,{cache:"no-cache"});
 e.respondWith(fetch(req).then(r=>{if(r.ok&&new URL(e.request.url).origin==location.origin){const cp=r.clone();caches.open(C).then(c=>c.put(e.request,cp))}return iso(r)})
  .catch(()=>caches.match(e.request,{ignoreSearch:true}).then(r=>r?iso(r):Response.error())))});
