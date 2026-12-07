/* Cross-Origin Isolation Service Worker for static GitHub Pages hosting.
 * Enables SharedArrayBuffer + unkernel SMP (cpus > 1) without custom server headers. */
if (typeof window === "undefined") {
  self.addEventListener("install", () => self.skipWaiting());
  self.addEventListener("activate", (e) => e.waitUntil(self.clients.claim()));

  self.addEventListener("fetch", (e) => {
    const req = e.request;
    if (req.cache === "only-if-cached" && req.mode !== "same-origin") return;

    e.respondWith(
      fetch(req)
        .then((resp) => {
          if (resp.status === 0) return resp;
          const headers = new Headers(resp.headers);
          headers.set("Cross-Origin-Embedder-Policy", "require-corp");
          headers.set("Cross-Origin-Opener-Policy", "same-origin");
          headers.set("Cross-Origin-Resource-Policy", "same-origin");
          return new Response(resp.body, {
            status: resp.status,
            statusText: resp.statusText,
            headers,
          });
        })
        .catch((err) => {
          console.error("[coi-sw] fetch failed:", err);
          throw err;
        })
    );
  });
} else {
  (() => {
    if (window.crossOriginIsolated || !("serviceWorker" in navigator)) return;
    if (sessionStorage.getItem("cz_coi_reloaded")) return;

    navigator.serviceWorker
      .register("./coi-serviceworker.js")
      .then((reg) => {
        const reloadOnce = () => {
          if (!window.crossOriginIsolated && !sessionStorage.getItem("cz_coi_reloaded")) {
            sessionStorage.setItem("cz_coi_reloaded", "1");
            window.location.reload();
          }
        };
        if (reg.active && !navigator.serviceWorker.controller) {
          reloadOnce();
        } else if (reg.installing) {
          reg.installing.addEventListener("statechange", () => {
            if (reg.active) reloadOnce();
          });
        }
      })
      .catch(() => {
        /* Fallback cleanly to single-CPU mode if service workers are unavailable */
      });
  })();
}
