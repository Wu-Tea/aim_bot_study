import { Select } from "./controls";
import { OrbitCalibration } from "./orbit-calibration";
import React, { useMemo, useState } from "react";
import { copy } from "./bridge";
import { FieldHelp, fieldNumber } from "./field-help";
import { material } from "./materials";
import {
  interpolate,
  curvePath,
  evaluateCurve,
  displayPoints,
  curveLabel,
  runtimeMapping,
} from "./curve-preview";

const decode = (text) => text.split(";").map((p) => p.split(":").map(Number));
const encode = (points) => points.map((p) => p.join(":")).join(";");
const sameCurve = (a, b) =>
  !!a &&
  !!b &&
  Object.entries(runtimeMapping(a)).every(
    ([key, value]) => Math.abs(value - runtimeMapping(b)[key]) < 1e-9,
  ) &&
  [...a.points, ...b.points].every(
    ([x]) => Math.abs(interpolate(a.points, x) - interpolate(b.points, x)) < 1e-7,
  );

export function curveOptions(library, snapshots, preset) {
  const options = [...library];
  const selected = snapshots.map((snapshot, index) => {
    let match = options.find((e) => e.name === snapshot.name && sameCurve(e, snapshot));
    if (!match && snapshot === preset) {
      match = library.find((e) => e.readonly && sameCurve(e, snapshot));
    }
    if (!match) {
      match = { ...snapshot, id: `snapshot-${index}` };
      options.push(match);
    }
    return match.id;
  });
  return { options, selected };
}

const optionLabel = (curve) =>
  curveLabel(curve) + (curve.id.startsWith("snapshot-") ? "（配置内副本）" : "");

const inputSnapshot = (profile, seeds) => {
  const v = profile.values;
  if (!v["gamepad.follow_response_curve"]) return { name: "线性 1:1", points: seeds.linear };
  if (
    v["gamepad.output_transfer.enabled"] &&
    v["gamepad.output_transfer.response_model"] === "output_lut" &&
    v["gamepad.output_transfer.custom_points"]
  ) {
    const prefix = "gamepad.output_transfer.";
    const start = v[prefix + "deadzone"],
      end = v[prefix + "outer_deadzone"] ?? 0;
    return {
      name: v[prefix + "curve_name"] || "手柄转译曲线",
      points: decode(v[prefix + "custom_points"]),
      deadzone: { start: v[prefix + "input_start"] ?? 0, end: v[prefix + "input_end"] ?? 0 },
      compensation: {
        start: start + (1 - start - end) * (v[prefix + "output_start"] ?? 0),
        end: end + (1 - start - end) * (v[prefix + "output_end"] ?? 0),
      },
    };
  }
  if (profile.input_curve) return profile.input_curve;
  if (!v["gamepad.output_transfer.enabled"]) return profile.curve.definition;
  return { name: "线性 1:1", points: seeds.linear };
};

export function CurveSettings({ draft, seeds, library, ready, fields, setValue, onStage, active }) {
  const [probe, setProbe] = useState(50);
  const verticalFields = fields.filter((f) => f.path.endsWith("_vertical_initial_scale"));
  const horizontalFields = fields.filter((f) => f.path.endsWith("_free_initial_scale"));
  const [showVertical, setShowVertical] = useState(false);
  const splitAxes = showVertical || verticalFields.some((f) => draft.values[f.path] > 0);
  const calibrationFields = splitAxes ? [...horizontalFields, ...verticalFields] : horizontalFields;
  const toggleAxes = (enabled) => {
    setShowVertical(enabled);
    if (!enabled) onStage(draft.curve, Object.fromEntries(verticalFields.map((f) => [f.path, 0])));
  };
  const aiSnapshot = draft.curve.definition;
  const manualSnapshot = inputSnapshot(draft, seeds);
  const catalog = useMemo(
    () =>
      curveOptions(
        library,
        [manualSnapshot, aiSnapshot],
        draft.curve.algorithm !== "custom_lut" ? aiSnapshot : null,
      ),
    [library, draft.curve, draft.values, seeds],
  );
  const [inputId, aiId] = catalog.selected;
  const input = catalog.options.find((e) => e.id === inputId),
    ai = catalog.options.find((e) => e.id === aiId);
  const enabled = draft.values["gamepad.output_transfer.enabled"];
  const inputPoints = displayPoints(input);
  const inputResponse = evaluateCurve(input, probe / 100);
  const aiResponse = evaluateCurve(ai, probe / 100);

  const selection = (nextInput = input, nextAi = ai) => ({
    curve: {
      algorithm: "custom_lut",
      definition: {
        ...copy(nextAi),
        schema_version: Object.values(runtimeMapping(nextAi)).some(Boolean) ? 2 : 1,
        kind: "normalized_stick_response",
        interpolation: "piecewise_linear",
      },
    },
    values: {
      "gamepad.follow_response_curve": true,
      "gamepad.output_transfer.enabled": true,
      "gamepad.output_transfer.response_model": "output_lut",
      "gamepad.output_transfer.custom_points": encode(nextInput.points),
      "gamepad.output_transfer.curve_name": nextInput.name,
      "gamepad.output_transfer.deadzone": 0,
      "gamepad.output_transfer.outer_deadzone": 0,
      ...Object.fromEntries(
        Object.entries(runtimeMapping(nextInput)).map(([key, value]) => [
          "gamepad.output_transfer." + key,
          value,
        ]),
      ),
      "gamepad.output_transfer.axial": enabled
        ? draft.values["gamepad.output_transfer.axial"]
        : false,
    },
  });
  const stage = (nextInput, nextAi) => {
    const next = selection(nextInput, nextAi);
    onStage(next.curve, next.values);
  };

  return (
    <>
      <section className="curve-settings-preview" aria-label="当前选择的曲线预览" {...material("card")}>
        <div className="curve-use-selectors">
          <div className="curve-input-field">
            <div className="field-label">
              <label htmlFor="input-curve">手柄转译曲线</label>
            </div>
            <Select
              id="input-curve"
              value={inputId}
              disabled={!ready}
              onChange={(e) =>
                stage(
                  catalog.options.find((item) => item.id === e.target.value),
                  ai,
                )
              }
            >
              {catalog.options.map((e) => (
                <option key={e.id} value={e.id}>
                  {optionLabel(e)}
                </option>
              ))}
            </Select>
          </div>
          <div className="stack">
            <div className="field-label">
              <label htmlFor="ai-curve">AI 响应曲线</label>
              <FieldHelp
                field={{
                  label: "AI 响应曲线",
                  help: "选择游戏当前使用的响应曲线。AI 据此将镜头速度换算为推杆量。",
                }}
              />
            </div>
            <Select
              id="ai-curve"
              value={aiId}
              disabled={!ready}
              onChange={(e) =>
                stage(
                  input,
                  catalog.options.find((item) => item.id === e.target.value),
                )
              }
            >
              {catalog.options.map((e) => (
                <option key={e.id} value={e.id}>
                  {optionLabel(e)}
                </option>
              ))}
            </Select>
          </div>
        </div>

        <div className="curve-settings-body">
          <div className="chart">
            <div className="curve-legend">
              <span className="curve-key-output">手动输出</span>
              <span className="curve-key-target">AI 响应</span>
            </div>
            <div className="chart-title">
              <span>输出 / 响应 %</span>
              <span>输入 %</span>
            </div>
            <svg
              viewBox="0 0 660 280"
              aria-label="手柄转译曲线与 AI 响应曲线"
              className="curve-composition-plot"
            >
              {[0, 0.25, 0.5, 0.75, 1].map((f) => (
                <g key={f}>
                  <path
                    d={`M50 ${230 - f * 200}H610M${50 + f * 560} 30V230`}
                    stroke="var(--line-muted)"
                  />
                  <text x="6" y={234 - f * 200}>
                    {f * 100}
                  </text>
                  <text x={50 + f * 560} y="260" textAnchor="middle">
                    {f * 100}
                  </text>
                </g>
              ))}
              <path
                id="aiPreviewCurve"
                d={curvePath(displayPoints(ai), 230, 200)}
                fill="none"
                stroke="var(--accent)"
                strokeWidth="3.5"
              />
              <path
                id="inputPreviewCurve"
                d={curvePath(inputPoints, 230, 200)}
                fill="none"
                stroke="var(--warning)"
                strokeWidth="2"
                strokeDasharray="9 5"
              />
              <path
                d={`M${50 + probe * 5.6} 30V230`}
                stroke="var(--muted)"
                strokeDasharray="3 5"
              />
              <circle
                cx={50 + probe * 5.6}
                cy={230 - aiResponse * 200}
                r="5"
                fill="var(--paper)"
                stroke="var(--accent)"
                strokeWidth="2"
              />
              <circle
                cx={50 + probe * 5.6}
                cy={230 - inputResponse * 200}
                r="3.5"
                fill="var(--warning)"
              />
            </svg>
          </div>

          <aside className="curve-preview-values">
            <div className="curve-probe-control">
              <label htmlFor="curve-preview-probe">
                试算输入 <output>{probe}%</output>
              </label>
              <input
                id="curve-preview-probe"
                type="range"
                min="0"
                max="100"
                value={probe}
                onChange={(e) => setProbe(Number(e.target.value))}
              />
            </div>
            <dl className="curve-readout">
              <div>
                <dt>手动输出</dt>
                <dd>{(inputResponse * 100).toFixed(2)}%</dd>
              </div>
              <div>
                <dt>AI 响应</dt>
                <dd>{(aiResponse * 100).toFixed(2)}%</dd>
              </div>
            </dl>
          </aside>
        </div>
      </section>

      <section className="curve-calibration" {...material("card")}>
        <div className="tuning-panel-header">
          <h2>响应标定</h2>
          <label>分别设置水平和垂直<input type="checkbox" className="switch" checked={splitAxes}
            onChange={(event) => toggleAxes(event.target.checked)} /></label>
        </div>
        <div className="curve-prior-grid">
          {calibrationFields.map((f) => {
              const vertical = verticalFields.includes(f);
              const label = splitAxes && !vertical ? f.label + "水平" : f.label;
              const horizontalValue = draft.values[f.path.replace("_vertical_initial_scale", "_free_initial_scale")];
              return (
              <div className="stack" key={f.path}>
                <div className="field-label">
                  <label htmlFor={"f-" + f.path}>{label}</label>
                  <FieldHelp field={f} value={draft.values[f.path]} />
                </div>
                <span className="number">
                  <input
                    id={"f-" + f.path}
                    aria-label={label}
                    type="number"
                    min="0"
                    step="any"
                    placeholder={vertical ? String(horizontalValue || "跟随水平") : "默认值"}
                    aria-invalid={
                      draft.values[f.path] !== 0 &&
                      (!Number.isFinite(draft.values[f.path]) || draft.values[f.path] < 80)
                    }
                    value={draft.values[f.path] === 0 ? "" : fieldNumber(f, draft.values[f.path])}
                    onChange={(e) =>
                      setValue(f.path, e.target.value === "" ? 0 : Number(e.target.value))
                    }
                  />
                  <span>px/s</span>
                </span>
              </div>
              );
            })}
        </div>
        <OrbitCalibration key={draft.revision} active={active} onApply={(mode, x, y) => {
          const prefix = "gamepad.ai_aim." + (mode === "ads" ? "ads" : "body");
          onStage(draft.curve, { [prefix + "_free_initial_scale"]: x, [prefix + "_vertical_initial_scale"]: y });
        }} />
      </section>
    </>
  );
}
