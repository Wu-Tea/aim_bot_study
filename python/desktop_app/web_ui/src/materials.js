import "./materials.css";

export const DEFAULT_THEME = "frosted";
export const MATERIAL_THEMES = [
  { value: DEFAULT_THEME, label: "斑驳磨砂（默认）" },
  { value: "mottled", label: "斑驳玻璃" },
  { value: "gradient", label: "冷灰蓝渐变" },
];
export const SURFACE_MATERIALS = [
  { value: "auto", label: "随配色默认" },
  { value: "pure", label: "纯净柔雾" },
  { value: "frost", label: "细颗粒磨砂" },
  { value: "silk", label: "斜纹丝绸" },
  { value: "brushed", label: "细拉丝质感" },
  { value: "weave", label: "编织暗纹" },
  { value: "dots", label: "微点矩阵" },
];
// 20 curated color palettes rendered in pure CSS (resolution-independent).
export const TEXTURE_PRESETS = [
  "靛蓝时刻", "雪松烟", "月色薄雾", "京都暮色", "港湾晨光",
  "苔光", "柚子林", "极光原野", "鼠尾草地平线", "海藻森林",
  "低潮", "富士清晨", "雪国", "灯笼暮色", "鸟取沙丘",
  "秋日山脊", "柿色薄雾", "余烬梅红", "鸟居", "绯红地平线",
].map((label, index) => ({
  value: "texture-" + String(index + 1).padStart(2, "0"),
  label,
}));
export const DEFAULT_CUSTOM_THEME = Object.freeze({
  color1: "#6F98C2", color2: "#4E796F", color3: "#8C729D",
  frosted: true, transparency: 7, highlight: 55, pattern: "mottled", seed: 1261,
  surface: "auto",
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
  } else {
    delete root.dataset.backgroundPreset;
  }
  const surface = options?.surface && options.surface !== "auto" ? options.surface : "";
  if (surface) {
    root.dataset.surfaceMaterial = surface;
  } else {
    delete root.dataset.surfaceMaterial;
  }
  if (theme !== "custom") return;
  const resolved = options ?? DEFAULT_CUSTOM_THEME;
  root.style.setProperty("--custom-theme-image", customFoundation(resolved));
  root.style.setProperty("--custom-theme-transparency", resolved.transparency + "%");
  root.style.setProperty("--custom-theme-highlight", resolved.highlight + "%");
  // At higher transparency, soften content behind smooth glass to keep its labels readable.
  const smoothBlur = Math.max(0, (resolved.transparency - 12) * 6 / 28);
  root.style.setProperty("--custom-theme-smooth-filter", smoothBlur ? `blur(${smoothBlur.toFixed(2)}px)` : "none");
  root.toggleAttribute("data-custom-theme-frosted", resolved.frosted);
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
