// Apply the tab's preference before first paint, independently of other Pages sites.
const tapeTheme = window.matchMedia("(prefers-color-scheme: dark)");
let tapeThemeMode = "system";
try {
  const saved = sessionStorage.getItem("tape-theme");
  if (saved === "dark" || saved === "light") tapeThemeMode = saved;
} catch {
  // Follow the system when storage is disabled.
}

function applyTapeTheme() {
  const root = document.documentElement;
  const dark = tapeThemeMode === "system" ? tapeTheme.matches : tapeThemeMode === "dark";
  root.classList.toggle("dark", dark);
  root.classList.toggle("light", !dark);
  root.style.colorScheme = dark ? "dark" : "light";
}
applyTapeTheme();
tapeTheme.addEventListener("change", applyTapeTheme);
