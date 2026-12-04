import "./materials.css";

export const DEFAULT_THEME = "frosted";
export const MATERIAL_THEMES = [
  { value: DEFAULT_THEME, label: "斑驳磨砂（默认）" },
  { value: "mottled", label: "斑驳玻璃" },
  { value: "gradient", label: "冷灰蓝渐变" },
];
// Texture studies by Damir Sokolovsky, in publication order:
// https://x.com/heydamir/status/2127852614994075657
const textureFiles = import.meta.glob("./assets/texture-gradients/texture-*.webp", {
  eager: true, query: "?url&no-inline", import: "default",
});
export const TEXTURE_PRESETS = [
  "靛蓝时刻", "雪松烟", "月色薄雾", "京都暮色", "港湾晨光",
  "苔光", "柚子林", "极光原野", "鼠尾草地平线", "海藻森林",
  "低潮", "富士清晨", "雪国", "灯笼暮色", "鸟取沙丘",
  "秋日山脊", "柿色薄雾", "余烬梅红", "鸟居", "绯红地平线",
].map((label, index) => {
  const value = "texture-" + String(index + 1).padStart(2, "0");
  return { value, label, image: textureFiles[`./assets/texture-gradients/${value}.webp`] };
});
export const DEFAULT_CUSTOM_THEME = Object.freeze({
  color1: "#6F98C2", color2: "#4E796F", color3: "#8C729D",
  frosted: true, transparency: 7, highlight: 55, pattern: "mottled", seed: 1261,
});

function customFoundation({ color1, color2, color3, pattern, seed }) {
  // Each patch mixes into the dark base first, so overlaps stay within the same brightness range.
  const shade = (color) => `color-mix(in srgb, #${color.replace(/^#/, "")} 17%, var(--bg))`;
  const first = shade(color1), second = shade(color2);
  if (pattern === "linear") {
    return `linear-gradient(138deg, ${first} 0%, ${second} 57%, var(--bg) 94%)`;
  }
  if (pattern === "multi") {
    return `radial-gradient(ellipse 37% 42% at 40% 13%, ${first}, transparent 92%),
      radial-gradient(ellipse 41% 48% at 88% 35%, ${shade(color3)}, transparent 95%),
      radial-gradient(ellipse 53% 31% at 46% 68%, ${second}, transparent 94%)`;
  }
  // Theme changes reuse the saved seed so the same patches survive a restart.
  let state = seed;
  const vary = (center, range) => {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    return center + Math.round(range * (state / 0x80000000 - 1));
  };
  return [[48, 14, first], [84, 40, first], [43, 66, second], [12, 33, first]]
    .map(([x, y, color]) => {
      const width = vary(29, 8), height = vary(33, 8);
      return `radial-gradient(ellipse ${width}% ${height}% at ${vary(x, 8)}% ${vary(y, 6)}%, ${color} 9%, transparent 93%)`;
    })
    .join(", ");
}

export const materialThemeEvents = new EventTarget();

export function publishMaterialTheme(theme = DEFAULT_THEME, options = DEFAULT_CUSTOM_THEME) {
  materialThemeEvents.dispatchEvent(new CustomEvent("change", { detail: { theme, options } }));
}

export function bindMaterialRenderer(root) {
  const render = ({ detail }) => renderMaterialTheme(root, detail);
  materialThemeEvents.addEventListener("change", render);
  return () => materialThemeEvents.removeEventListener("change", render);
}

function renderMaterialTheme(root, { theme, options }) {
  const texture = TEXTURE_PRESETS.find(({ value }) => value === theme);
  root.dataset.materialFinish = texture ? DEFAULT_THEME : theme;
  if (texture) {
    root.dataset.backgroundPreset = texture.value;
    root.style.setProperty("--texture-background", `url("${texture.image}")`);
  } else {
    delete root.dataset.backgroundPreset;
    root.style.removeProperty("--texture-background");
  }
  if (theme !== "custom") return;
  root.style.setProperty("--custom-theme-image", customFoundation(options));
  root.style.setProperty("--custom-theme-transparency", options.transparency + "%");
  root.style.setProperty("--custom-theme-highlight", options.highlight + "%");
  // At higher transparency, soften content behind smooth glass to keep its labels readable.
  const smoothBlur = Math.max(0, (options.transparency - 12) * 6 / 28);
  root.style.setProperty("--custom-theme-smooth-filter", smoothBlur ? `blur(${smoothBlur.toFixed(2)}px)` : "none");
  root.toggleAttribute("data-custom-theme-frosted", options.frosted);
}

const layers = {
  foundation: Object.freeze({ "data-material": "foundation" }),
  card: Object.freeze({ "data-material": "card" }),
  overlay: Object.freeze({ "data-material": "overlay" }),
};
const frosted = Object.freeze({ ...layers.overlay, "data-material-frosted": "" });
const picker = Object.freeze({ "data-material-picker": "" });

/** Spread onto an existing element, for example <section {...material("card")} />.
 * @param {"foundation" | "card" | "overlay"} level
 */
export function material(level) {
  return layers[level];
}

/** Frosted overlay for compact, transient menus and popovers. */
export function frostedMaterial() {
  return frosted;
}

/** Frosted overlay for a select's native picker. The field keeps its own style. */
export function pickerMaterial() {
  return picker;
}
