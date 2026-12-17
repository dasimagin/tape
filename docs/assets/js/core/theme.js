(() => {
  const picker = document.createElement("fieldset");
  picker.className = "tape-theme";
  picker.setAttribute("aria-label", "Color theme");
  picker.innerHTML = `
    {{ range $mode := slice "System" "Light" "Dark" }}
      {{ $icon := index (dict "System" "desktop-computer" "Light" "sun" "Dark" "moon") $mode }}
      <label title="{{ $mode }}">
        <input type="radio" name="tape-theme" value="{{ lower $mode }}" aria-label="{{ $mode }}">
        {{ partial "utils/icon.html" (dict "name" $icon "attributes" `width="18" height="18"`) }}
      </label>
    {{ end }}`;
  for (const input of picker.querySelectorAll("input")) input.checked = input.value === tapeThemeMode;
  picker.onchange = ({ target }) => {
    tapeThemeMode = target.value;
    applyTapeTheme();
    try {
      sessionStorage.setItem("tape-theme", tapeThemeMode);
    } catch {
      // The control still works when storage is disabled.
    }
  };
  document.body.append(picker);
})();
