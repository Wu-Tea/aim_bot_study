import React, { useState } from "react";
import { Popover } from "radix-ui";
import { Check, Palette, Shuffle, X } from "lucide-react";
import { Field, isFieldValid } from "./fields";
import { IconButton, Select } from "./controls";
import {
  DEFAULT_CUSTOM_THEME,
  DEFAULT_THEME,
  frostedMaterial,
  MATERIAL_THEMES,
  publishMaterialTheme,
  SURFACE_MATERIALS,
  TEXTURE_PRESETS,
} from "./materials";

const color3 = { path: "color3", label: "底板颜色 3", kind: "color" };
const fields = [
  { path: "color1", label: "底板颜色 1", kind: "color" },
  { path: "color2", label: "底板颜色 2", kind: "color" },
  color3,
  { path: "frosted", label: "磨砂", kind: "bool" },
  { path: "transparency", label: "材质透明度", kind: "float", unit: "%", scale: 1, limits: [0, 40] },
  { path: "highlight", label: "卡片高光", kind: "float", unit: "%", scale: 1, limits: [0, 100] },
];
const isValid = (options) => fields.every((field) => isFieldValid(field, options[field.path]));

export function ThemeEditor({ appearance, saving, onSave }) {
  const [open, setOpen] = useState(false);
  const [editSession, setEditSession] = useState(0);
  const changeOpen = (next) => {
    if (saving) return;
    if (next) setEditSession(session => session + 1);
    else publishMaterialTheme(appearance.theme, appearance.custom_theme);
    setOpen(next);
  };

  return (
    <Popover.Root open={open} onOpenChange={changeOpen}>
      <Popover.Trigger asChild>
        <IconButton className="theme-trigger" label="主题" disabled={saving}>
          <Palette aria-hidden size={16} /><span>主题</span>
        </IconButton>
      </Popover.Trigger>
      <Popover.Portal>
        <Popover.Content {...frostedMaterial()} className="dialog-content theme-editor" aria-label="主题设置"
          side="right" align="end" sideOffset={10} collisionPadding={12}
          onKeyDown={event => {
            if ((event.ctrlKey || event.metaKey) && event.key === "s") {
              event.preventDefault();
              event.currentTarget.querySelector("form").requestSubmit();
            }
          }}>
          <ThemeEditorPanel key={editSession} appearance={appearance} saving={saving} onSave={onSave}
            onCancel={() => changeOpen(false)} onSaved={() => setOpen(false)} />
        </Popover.Content>
      </Popover.Portal>
    </Popover.Root>
  );
}

function ThemeEditorPanel({ appearance, saving, onSave, onCancel, onSaved }) {
  const [theme, setTheme] = useState(appearance.theme);
  const [draft, setDraft] = useState(appearance.custom_theme ?? DEFAULT_CUSTOM_THEME);
  const [surfaceChanged, setSurfaceChanged] = useState(false);
  const [error, setError] = useState("");
  const options = draft ? { ...DEFAULT_CUSTOM_THEME, ...draft } : DEFAULT_CUSTOM_THEME;
  const texture = TEXTURE_PRESETS.find(({ value }) => value === theme);
  const valid = theme !== "custom" || isValid(options);

  const preview = (nextTheme, nextOptions) => {
    setTheme(nextTheme);
    setError("");
    if (nextTheme !== "custom" || isValid(nextOptions)) publishMaterialTheme(nextTheme, nextOptions);
  };
  const edit = (key, value) => {
    const next = { ...options, [key]: value };
    if (next.pattern !== "multi" && !isFieldValid(color3, next.color3)) next.color3 = DEFAULT_CUSTOM_THEME.color3;
    setDraft(next);
    preview("custom", next);
  };
  const changeSurface = (nextSurface) => {
    const next = { ...options, surface: nextSurface };
    setDraft(next);
    setSurfaceChanged(true);
    preview(theme, next);
  };
  const reset = () => {
    setDraft(null);
    setSurfaceChanged(false);
    preview(DEFAULT_THEME, DEFAULT_CUSTOM_THEME);
  };
  const save = async (event) => {
    event.preventDefault();
    if (saving || !valid) return;
    setError("");
    try {
      const custom =
        theme === "custom" ? options
        : draft === null ? null
        : surfaceChanged || options.surface !== "auto" ? options
        : undefined;
      await onSave(theme, custom);
      onSaved();
    } catch (reason) {
      setError("主题保存失败：" + reason.message);
    }
  };

  return (
    <>
        <h2>主题设置</h2>
        <IconButton className="dialog-close icon-button" label="关闭主题设置" onClick={onCancel} disabled={saving}>
          <X size={18} />
        </IconButton>
        <form onSubmit={save}>
          <fieldset className="modal-fields" disabled={saving}>
            <div className="row field-row">
              <div className="field-label"><label htmlFor="theme-preset">主题预设</label></div>
              <Select id="theme-preset" className="theme-preset" value={texture ? "textures" : theme}
                onChange={({ target }) => preview(target.value === "textures" ? TEXTURE_PRESETS[0].value : target.value, options)}>
                {MATERIAL_THEMES.map(({ value, label }) => <option key={value} value={value}>{label}</option>)}
                <option value="textures">配色库（20 色）</option>
                <option value="custom">自定义</option>
              </Select>
            </div>
            <div className="row field-row">
              <div className="field-label"><label htmlFor="theme-surface">背景材质</label></div>
              <Select id="theme-surface" className="theme-preset" value={options.surface}
                onChange={({ target }) => changeSurface(target.value)}>
                {SURFACE_MATERIALS.map(({ value, label }) => <option key={value} value={value}>{label}</option>)}
              </Select>
            </div>
            {texture ? <fieldset className="texture-gallery">
              <legend>配色方案</legend>
              <div className="texture-grid">
                {TEXTURE_PRESETS.map(({ value, label }) => (
                  <label className="texture-choice" key={value}>
                    <input type="radio" name="texture-background" value={value} checked={value === theme}
                      onChange={() => preview(value, options)} />
                    <span className="texture-sample" aria-hidden="true">
                      {value === theme && <Check size={14} />}
                    </span>
                    <span>{label}</span>
                  </label>
                ))}
              </div>
            </fieldset> : <>
              <div className="row field-row">
                <div className="field-label"><label htmlFor="theme-pattern">背景样式</label></div>
                <div className="theme-pattern">
                  {options.pattern === "mottled" && <IconButton type="button" className="icon-button quiet" label="重新分布色块"
                    onClick={() => edit("seed", Math.floor(Math.random() * 0x100000000))}><Shuffle size={16} /></IconButton>}
                  <Select id="theme-pattern" className="theme-preset" value={options.pattern}
                    onChange={(event) => edit("pattern", event.target.value)}>
                    <option value="linear">线性渐变</option>
                    <option value="mottled">随机斑驳</option>
                    <option value="multi">三色叠加</option>
                  </Select>
                </div>
              </div>
              {fields.filter(field => field !== color3 || options.pattern === "multi").map((field) => (
                <Field key={field.path} field={field} value={options[field.path]} onChange={(value) => edit(field.path, value)} />
              ))}
            </>}
          </fieldset>
          {error && <p className="inline-error" role="alert">{error}</p>}
          <div className="actions">
            <button type="button" className="quiet theme-reset" onClick={reset} disabled={saving || (theme === DEFAULT_THEME && draft === null && options.surface === "auto")}><span>恢复默认</span></button>
            <button type="button" onClick={onCancel} disabled={saving}><span>取消</span></button>
            <button type="submit" className="primary" disabled={saving || !valid}><span>保存主题</span></button>
          </div>
        </form>
    </>
  );
}
