import "./materials.css";

export const DEFAULT_THEME = "frosted";
export const MATERIAL_THEMES = [
  { value: DEFAULT_THEME, label: "深空磨砂" },
  { value: "mottled", label: "深海光斑" },
  { value: "gradient", label: "冷灰蓝" },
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
export const GLASS_STYLES = [
  { value: "liquid", label: "液态玻璃" },
  { value: "airy", label: "轻结构" },
  { value: "frosted", label: "经典磨砂" },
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

const presetById = Object.fromEntries(
  [...MATERIAL_THEMES, ...TEXTURE_PRESETS].map((item) => [item.value, item]),
);

// Unified palette catalog: Studio Classics + 20 Curated Palettes under one visual system.
export const PALETTE_GROUPS = [
  {
    id: "studio",
    label: "经典深空",
    items: ["frosted", "mottled", "gradient"].map((id) => presetById[id]),
  },
  {
    id: "cool",
    label: "冷调夜色",
    items: [
      "texture-01", "texture-03", "texture-04", "texture-05",
      "texture-11", "texture-12", "texture-13",
    ].map((id) => presetById[id]),
  },
  {
    id: "nature",
    label: "森野自然",
    items: [
      "texture-06", "texture-07", "texture-08", "texture-09",
      "texture-10", "texture-02", "texture-15",
    ].map((id) => presetById[id]),
  },
  {
    id: "warm",
    label: "暖调暮光",
    items: [
      "texture-14", "texture-16", "texture-17", "texture-18",
      "texture-19", "texture-20",
    ].map((id) => presetById[id]),
  },
];

export const DEFAULT_CUSTOM_THEME = Object.freeze({
  color1: "#6F98C2",
  color2: "#4E796F",
  color3: "#8C729D",
  frosted: true,
  transparency: 7,
  highlight: 55,
  pattern: "mottled",
  seed: 1261,
  surface: "auto",
  glass: "liquid",
  translucency: 45,
});

function customFoundation({ color1, color2, color3, pattern, seed }) {
  const shade = (color) => `color-mix(in srgb, #${color.replace(/^#/, "")} 22%, var(--bg))`;
  const first = shade(color1),
    second = shade(color2);
  if (pattern === "linear") {
    return `linear-gradient(132deg, ${first} 0%, ${second} 58%, var(--bg) 96%)`;
  }
  if (pattern === "multi") {
    return `radial-gradient(ellipse 38% 44% at 38% 14%, ${first}, transparent 90%),
      radial-gradient(ellipse 42% 48% at 86% 36%, ${shade(color3)}, transparent 92%),
      radial-gradient(ellipse 54% 34% at 44% 70%, ${second}, transparent 92%)`;
  }
  let state = seed;
  const vary = (center, range) => {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    return center + Math.round(range * (state / 0x80000000 - 1));
  };
  return [
    [48, 14, first],
    [84, 40, first],
    [43, 66, second],
    [12, 33, first],
  ]
    .map(([x, y, color]) => {
      const width = vary(29, 8),
        height = vary(33, 8);
      return `radial-gradient(ellipse ${width}% ${height}% at ${vary(x, 8)}% ${vary(y, 6)}%, ${color} 10%, transparent 92%)`;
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
  const resolved = options ? { ...DEFAULT_CUSTOM_THEME, ...options } : DEFAULT_CUSTOM_THEME;
  const texture = TEXTURE_PRESETS.find(({ value }) => value === theme);
  root.dataset.materialFinish = texture ? DEFAULT_THEME : theme;
  if (texture) {
    root.dataset.backgroundPreset = texture.value;
  } else {
    delete root.dataset.backgroundPreset;
  }

  const surface = resolved.surface && resolved.surface !== "auto" ? resolved.surface : "";
  if (surface) {
    root.dataset.surfaceMaterial = surface;
  } else {
    delete root.dataset.surfaceMaterial;
  }

  // Unified Glass Finish & Translucency Dimension across ALL 23+ themes
  const glass = resolved.glass || "liquid";
  root.dataset.glassStyle = glass;
  const t = Math.max(0, Math.min(100, Number(resolved.translucency ?? 45))) / 100;
  const chromeAlpha = Math.round(82 - t * 62); // 82% -> 20%
  const cardAlpha = Math.round(84 - t * 54); // 84% -> 30%
  const menuAlpha = Math.round(92 - t * 28); // 92% -> 64%
  const blurPx = (6 + t * 12).toFixed(1); // 6px -> 18px
  root.style.setProperty("--chrome-alpha", chromeAlpha + "%");
  root.style.setProperty("--card-alpha", cardAlpha + "%");
  root.style.setProperty("--menu-alpha", menuAlpha + "%");
  root.style.setProperty("--glass-blur", blurPx + "px");

  if (theme === "custom") {
    const c1 = "#" + resolved.color1.replace(/^#/, "");
    const smoothBlur = Math.max(0, ((resolved.transparency - 12) * 6) / 28);
    root.style.setProperty("--custom-c1", c1);
    root.style.setProperty("--custom-theme-image", customFoundation(resolved));
    root.style.setProperty("--custom-theme-transparency", resolved.transparency + "%");
    root.style.setProperty("--custom-theme-highlight", resolved.highlight + "%");
    root.style.setProperty(
      "--custom-theme-smooth-filter",
      smoothBlur ? `blur(${smoothBlur.toFixed(2)}px)` : "none",
    );
    root.toggleAttribute("data-custom-theme-frosted", !!resolved.frosted);
  } else {
    root.style.removeProperty("--custom-c1");
  }
}

const layers = {
  foundation: Object.freeze({ "data-material": "foundation" }),
  card: Object.freeze({ "data-material": "card" }),
  overlay: Object.freeze({ "data-material": "overlay" }),
};
const frosted = Object.freeze({ ...layers.overlay, "data-material-frosted": "" });
const picker = Object.freeze({ "data-material-picker": "" });

export function material(level) {
  return layers[level];
}

export function frostedMaterial() {
  return frosted;
}

export function pickerMaterial() {
  return picker;
}
