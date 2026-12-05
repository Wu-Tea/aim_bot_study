import React, { useState } from "react";
import { Popover } from "radix-ui";
import { Check, Palette, Shuffle, X } from "lucide-react";
import { Field, isFieldValid } from "./fields";
import { IconButton, Select } from "./controls";
import {
  DEFAULT_CUSTOM_THEME,
  DEFAULT_THEME,
  frostedMaterial,
  GLASS_STYLES,
  PALETTE_GROUPS,
  publishMaterialTheme,
  SURFACE_MATERIALS,
} from "./materials";

const color3 = { path: "color3", label: "底板颜色 3", kind: "color" };
const customColorFields = [
  { path: "color1", label: "主色调", kind: "color" },
  { path: "color2", label: "辅色调", kind: "color" },
  color3,
  { path: "frosted", label: "磨砂", kind: "bool" },
  { path: "transparency", label: "材质透明度", kind: "float", unit: "%", scale: 1, limits: [0, 40] },
  { path: "highlight", label: "卡片高光", kind: "float", unit: "%", scale: 1, limits: [0, 100] },
];
const isValid = (options) =>
  customColorFields.every((field) => isFieldValid(field, options[field.path]));

export function ThemeEditor({ appearance, saving, onSave }) {
  const [open, setOpen] = useState(false);
  const [editSession, setEditSession] = useState(0);
  const changeOpen = (next) => {
    if (saving) return;
    if (next) setEditSession((session) => session + 1);
    else publishMaterialTheme(appearance.theme, appearance.custom_theme);
    setOpen(next);
  };

  return (
    <Popover.Root open={open} onOpenChange={changeOpen}>
      <Popover.Trigger asChild>
        <IconButton className="theme-trigger" label="主题" disabled={saving}>
          <Palette aria-hidden size={16} />
          <span>外观与主题</span>
        </IconButton>
      </Popover.Trigger>
      <Popover.Portal>
        <Popover.Content
          {...frostedMaterial()}
          className="dialog-content theme-editor"
          aria-label="主题设置"
          side="right"
          align="end"
          sideOffset={10}
          collisionPadding={12}
          onKeyDown={(event) => {
            if ((event.ctrlKey || event.metaKey) && event.key === "s") {
              event.preventDefault();
              event.currentTarget.querySelector("form").requestSubmit();
            }
          }}
        >
          <ThemeEditorPanel
            key={editSession}
            appearance={appearance}
            saving={saving}
            onSave={onSave}
            onCancel={() => changeOpen(false)}
            onSaved={() => setOpen(false)}
          />
        </Popover.Content>
      </Popover.Portal>
    </Popover.Root>
  );
}

function ThemeEditorPanel({ appearance, saving, onSave, onCancel, onSaved }) {
  const [theme, setTheme] = useState(appearance.theme);
  const [mode, setMode] = useState(appearance.theme === "custom" ? "custom" : "presets");
  const [draft, setDraft] = useState(appearance.custom_theme ?? DEFAULT_CUSTOM_THEME);
  const [optionsChanged, setOptionsChanged] = useState(false);
  const [error, setError] = useState("");

  const options = draft ? { ...DEFAULT_CUSTOM_THEME, ...draft } : DEFAULT_CUSTOM_THEME;
  const valid = theme !== "custom" || isValid(options);

  const preview = (nextTheme, nextOptions) => {
    setTheme(nextTheme);
    setError("");
    if (nextTheme !== "custom" || isValid(nextOptions)) {
      publishMaterialTheme(nextTheme, nextOptions);
    }
  };

  const editCustom = (key, value) => {
    const next = { ...options, [key]: value };
    if (next.pattern !== "multi" && !isFieldValid(color3, next.color3)) {
      next.color3 = DEFAULT_CUSTOM_THEME.color3;
    }
    setDraft(next);
    preview("custom", next);
  };

  const editChrome = (key, value) => {
    const next = { ...options, [key]: value };
    setDraft(next);
    setOptionsChanged(true);
    preview(theme, next);
  };

  const reset = () => {
    setDraft(null);
    setOptionsChanged(false);
    setMode("presets");
    preview(DEFAULT_THEME, DEFAULT_CUSTOM_THEME);
  };

  const hasCustomChrome =
    optionsChanged ||
    options.surface !== "auto" ||
    options.glass !== "liquid" ||
    options.translucency !== 45;

  const isDefaultState =
    theme === DEFAULT_THEME &&
    draft === null &&
    options.surface === "auto" &&
    options.glass === "liquid" &&
    options.translucency === 45;

  const save = async (event) => {
    event.preventDefault();
    if (saving || !valid) return;
    setError("");
    try {
      const custom =
        theme === "custom"
          ? options
          : draft === null
            ? null
            : hasCustomChrome
              ? options
              : undefined;
      await onSave(theme, custom);
      onSaved();
    } catch (reason) {
      setError("主题保存失败：" + reason.message);
    }
  };

  return (
    <>
      <h2>外观与主题</h2>
      <IconButton
        className="dialog-close icon-button"
        label="关闭主题设置"
        onClick={onCancel}
        disabled={saving}
      >
        <X size={18} />
      </IconButton>

      <form onSubmit={save}>
        <div className="theme-scroll">
        <fieldset className="modal-fields" disabled={saving}>
          {/* Unified 3-Layer Controls: Glass Finish, Translucency, Surface Grain */}
          <div className="theme-glass-section">
            <div className="row field-row">
              <div className="field-label">
                <span>界面质感</span>
              </div>
              <div className="glass-style-pills" role="radiogroup" aria-label="界面质感">
                {GLASS_STYLES.map(({ value, label }) => (
                  <button
                    key={value}
                    type="button"
                    role="radio"
                    aria-checked={options.glass === value}
                    className={options.glass === value ? "active" : ""}
                    onClick={() => editChrome("glass", value)}
                  >
                    {label}
                  </button>
                ))}
              </div>
            </div>

            <div className="row field-row">
              <div className="field-label">
                <label htmlFor="theme-translucency">界面通透度</label>
              </div>
              <div className="rowcontrol">
                <input
                  id="theme-translucency"
                  type="range"
                  min="0"
                  max="100"
                  step="1"
                  value={options.translucency}
                  style={{
                    background: `linear-gradient(to right, var(--accent) ${options.translucency}%, var(--line) 0)`,
                  }}
                  onChange={(e) => editChrome("translucency", Number(e.target.value))}
                />
                <span className="translucency-readout">{Math.round(options.translucency)}%</span>
              </div>
            </div>

            <div className="row field-row">
              <div className="field-label">
                <label htmlFor="theme-surface">表面纹理</label>
              </div>
              <Select
                id="theme-surface"
                className="theme-preset"
                value={options.surface}
                onChange={({ target }) => editChrome("surface", target.value)}
              >
                {SURFACE_MATERIALS.map(({ value, label }) => (
                  <option key={value} value={value}>
                    {label}
                  </option>
                ))}
              </Select>
            </div>
          </div>

          {/* Unified Palette Source Switch: Curated Gallery vs Custom Mixer */}
          <div className="theme-mode-tabs" role="tablist" aria-label="配色来源">
            <button
              type="button"
              role="tab"
              aria-selected={mode === "presets"}
              className={mode === "presets" ? "active" : ""}
              onClick={() => {
                setMode("presets");
                if (theme === "custom") preview(DEFAULT_THEME, options);
              }}
            >
              预设色板（23）
            </button>
            <button
              type="button"
              role="tab"
              aria-selected={mode === "custom"}
              className={mode === "custom" ? "active" : ""}
              onClick={() => {
                setMode("custom");
                preview("custom", options);
              }}
            >
              自定义调色
            </button>
          </div>

          {mode === "presets" ? (
            <div className="palette-catalog">
              {PALETTE_GROUPS.map((group) => (
                <fieldset className="texture-gallery" key={group.id}>
                  <legend>{group.label}</legend>
                  <div className="texture-grid">
                    {group.items.map(({ value, label }) => (
                      <label className="texture-choice" key={value}>
                        <input
                          type="radio"
                          name="texture-background"
                          value={value}
                          checked={value === theme}
                          onChange={() => preview(value, options)}
                        />
                        <span className="texture-sample" aria-hidden="true">
                          {value === theme && <Check size={13} />}
                        </span>
                        <span>{label}</span>
                      </label>
                    ))}
                  </div>
                </fieldset>
              ))}
            </div>
          ) : (
            <div className="custom-mixer">
              <div className="row field-row">
                <div className="field-label">
                  <label htmlFor="theme-pattern">背景样式</label>
                </div>
                <div className="theme-pattern">
                  {options.pattern === "mottled" && (
                    <IconButton
                      type="button"
                      className="icon-button quiet"
                      label="重新分布色块"
                      onClick={() => editCustom("seed", Math.floor(Math.random() * 0x100000000))}
                    >
                      <Shuffle size={15} />
                    </IconButton>
                  )}
                  <Select
                    id="theme-pattern"
                    className="theme-preset"
                    value={options.pattern}
                    onChange={(event) => editCustom("pattern", event.target.value)}
                  >
                    <option value="linear">线性渐变</option>
                    <option value="mottled">随机斑驳</option>
                    <option value="multi">三色叠加</option>
                  </Select>
                </div>
              </div>
              {customColorFields
                .filter((field) => field !== color3 || options.pattern === "multi")
                .map((field) => (
                  <Field
                    key={field.path}
                    field={field}
                    value={options[field.path]}
                    onChange={(value) => editCustom(field.path, value)}
                  />
                ))}
            </div>
          )}
        </fieldset>
        </div>

        {error && (
          <p className="inline-error" role="alert">
            {error}
          </p>
        )}

        <div className="actions">
          <button
            type="button"
            className="quiet theme-reset"
            onClick={reset}
            disabled={saving || isDefaultState}
          >
            <span>恢复默认</span>
          </button>
          <button type="button" onClick={onCancel} disabled={saving}>
            <span>取消</span>
          </button>
          <button type="submit" className="primary" disabled={saving || !valid}>
            <span>保存主题</span>
          </button>
        </div>
      </form>
    </>
  );
}
