/* Home and Device follow the native appearance. No printer commands or network requests.
   Camera frames, video, and model thumbnails are left unfiltered. */
(() => {
  const page = location.pathname;
  const legacy = ["0", "2"].includes(new URLSearchParams(location.search).get("path"));
  const current = /^\/web\/flutter_web\/(home|device_control)\/?$/.test(page);
  if (!legacy && !current) return;

  const dark = new URLSearchParams(location.search).get("dark_mode") === "1";
  window.__orcaDarkActive = dark;
  if (!dark) return;

  document.documentElement.style.backgroundColor = "#2d2d31";
  document.documentElement.style.colorScheme = "dark";
  const meta = document.querySelector('meta[name="theme-color"]');
  if (meta) meta.setAttribute("content", "#2d2d31");
})();
