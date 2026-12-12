import { Select } from "./controls";
import React from "react";
import { fmt } from "./bridge";
import { FieldHelp, fieldNumber } from './field-help';
export const isColorField = (field) => field.kind === "color" || [
  "runtime.vision.enemy_marker_color",
  "runtime.vision.friendly_marker_color",
].includes(field.path);

// Shared with save navigation; native validation still owns configuration writes.
export function mouseIssue(path, value, values) {
  if (!path.startsWith("mouse.") || typeof value !== "number") return "";
  if (path === "mouse.breakaway" && value < values?.["mouse.speed"]) return "手动脱离倍率不能低于辅助速度。";
  if (path === "mouse.ads_arrival_radius_px" && value > values?.["mouse.ads_pickup_radius_px"])
    return "定位完成半径不能大于定位基础半径。";
  if (path === "mouse.fov" && !(value > 0 && value < 180)) return "视野角要大于 0° 且小于 180°。";
  if (["mouse.sensitivity", "mouse.dpi", "mouse.ads_multiplier"].includes(path) && value <= 0)
    return "请输入大于 0 的数值。";
  if (path === "mouse.bodylock_range_px" && value > 0 && value < 16) return "请输入 0 或 16–2048 px。";
  if (["mouse.bodylock_accel_ms", "mouse.bodylock_decel_ms"].includes(path) && value > 0 && value < 1)
    return "请输入 0 或 1–250 ms。";
  return "";
}

export function isFieldValid(field, value, values) {
  if (field.sequence_keys) return !value || value.split(",").every(token => {
    const [key, delay, extra] = token.split("@");
    return Object.hasOwn(field.sequence_keys, key) && extra === undefined &&
      (delay === undefined || (/^\d+$/.test(delay) && Number(delay) <= 5000));
  });
  if (field.kind === "float" || field.kind === "int") {
    return typeof value === "number" && Number.isFinite(value) && !mouseIssue(field.path, value, values) &&
      value >= field.limits[0] && (field.limits[1] == null || value <= field.limits[1]) &&
      (!field.path.endsWith('_initial_scale') || value === 0 || value >= 80) &&
      (field.kind !== "int" || Number.isInteger(value));
  }
  return !isColorField(field) || /^#?[\da-f]{6}$/i.test(value ?? "");
}

export function Field({ field, value, onChange, values }) {
  const id = "f-" + field.path,
    scale = field.scale;
  const numeric = field.kind === "float" || field.kind === "int";
  const color = isColorField(field);
  const valid = isFieldValid(field, value, values);
  const legacyFireInput = field.path === "gamepad.auto_fire.manual_fire_input" && value === "both";
  return (
    <div className={"row field-row " + (!valid ? "invalid" : "")}>
      <div className="field-label">
        <label htmlFor={id}>{field.label}</label>
        <FieldHelp field={field} value={value}/>
      </div>
      {field.kind === "bool" ? (
        <input
          id={id}
          type="checkbox"
          className="switch"
          checked={!!value}
          onChange={(e) => onChange(e.target.checked)}
        />
      ) : field.choices ? (
        <Select
          id={id}
          value={value}
          aria-describedby={legacyFireInput ? id + "-legacy" : undefined}
          onChange={(e) => onChange(e.target.value)}
        >
          {legacyFireInput && <option value="both" hidden disabled>请选择</option>}
          {Object.entries(field.choices).map(([k, v]) => (
            <option key={k} value={k}>
              {v}
            </option>
          ))}
        </Select>
      ) : numeric ? (
        <div className="rowcontrol">
          {field.unit === "%" && !field.readonly && (
            <input
              type="range"
              aria-label={field.label + "滑块"}
              min={field.limits[0] * scale}
              max={field.limits[1] == null ? undefined : field.limits[1] * scale}
              step="0.1"
              style={{
                background: `linear-gradient(to right, var(--accent) ${valid ? ((value - field.limits[0]) / (field.limits[1] - field.limits[0])) * 100 : 0}%, var(--line) 0)`,
              }}
              value={
                typeof value === "number"
                  ? value * scale
                  : field.limits[0] * scale
              }
              onChange={(e) => onChange(Number(e.target.value) / scale)}
            />
          )}
          <span className="number">
            <input
              id={id}
              type="number"
              readOnly={field.readonly}
              aria-invalid={!valid}
              aria-describedby={!valid ? id + "-error" : undefined}
              min={field.limits[0] * scale}
              max={field.limits[1] == null ? undefined : field.limits[1] * scale}
              step={field.kind === "int" ? 1 : "any"}
              value={fieldNumber(field, value)}
              onChange={(e) =>
                onChange(
                  e.target.value === "" ? "" : Number(e.target.value) / scale,
                )
              }
            />
            <span>{field.unit}</span>
          </span>
        </div>
      ) : color ? (
        <div className="color-field">
          <input
            type="color"
            aria-label={field.label + "色盘"}
            title={"选择" + field.label}
            disabled={field.readonly}
            value={valid ? "#" + value.replace(/^#/, "") : "#ffffff"}
            onChange={(e) => onChange(e.target.value.toUpperCase())}
          />
          <input
            id={id}
            className="text-field"
            aria-invalid={!valid}
            aria-describedby={!valid ? id + "-error" : undefined}
            readOnly={field.readonly}
            value={value ?? ""}
            spellCheck={false}
            onChange={(e) => onChange(e.target.value)}
          />
        </div>
      ) : (
        <input
          id={id}
          className="text-field"
          readOnly={field.readonly}
          value={value ?? ""}
          onChange={(e) => onChange(e.target.value)}
        />
      )}
      {legacyFireInput && (
        <small className="field-legacy-note" id={id + "-legacy"}>
          当前配置仍为双键触发，选择 RB 或 RT 后保存。
        </small>
      )}
      {!valid && (
        <small className="field-error" id={id + "-error"}>
          {mouseIssue(field.path, value, values) || (color ? "请输入六位 HEX，例如 #FF00FF。" : <>
            {field.limits[1] == null ? `请输入不小于 ${field.limits[0] * scale} 的有限数值` : `${field.limits[0] * scale}–${field.limits[1] * scale}`} {field.unit}
            {field.kind === "int" ? "，请输入整数" : ""}
          </>)}
        </small>
      )}
    </div>
  );
}
