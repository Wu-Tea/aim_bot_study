import React from "react";
import { FileText } from "lucide-react";
import { rpc } from "./bridge";
import { FieldHelp } from "./field-help";
import { material } from "./materials";

export const launchModes = { vision: "AI 瞄准辅助", gamepad: "仅手柄转译" };

function frameRates(rates) {
  return [
    ["全程平均", "vision_frames", "elapsed_ns"],
    ["开镜平均", "aim_frames", "aim_ns"],
    ["近 5 秒开镜", "recent_aim_frames", "recent_aim_ns"],
  ].map(([label, count, duration]) => ({
    label,
    value:
      rates?.[duration] > 0 && Number.isFinite(rates[count])
        ? ((rates[count] * 1e9) / rates[duration]).toFixed(1)
        : "—",
  }));
}

export function RuntimeStrip({ status, state, profileName, mouseEdition }) {
  const mouse = status.record ? status.record.input_mode === "mouse" : mouseEdition;
  return (
    <footer className="runtime-strip" aria-label="运行状态与帧率">
      <span className="run-state" role="status">
        <i className={"dot " + (status.record ? "" : "off")} />
        {state}
      </span>
      {profileName && (
        <span className="runtime-profile" title={profileName}>
          运行配置：{profileName}
        </span>
      )}
      {status.record && (
        <span className="runtime-mode-chip">
          {mouse ? "鼠标控制" : status.record.vision_enabled === false
            ? launchModes.gamepad
            : launchModes.vision}
        </span>
      )}
      {mouse && <div className="runtime-fps"><span>控制频率 <strong>{status.mouse_rates?.tick_hz?.toFixed(1) ?? "—"}</strong> Hz</span></div>}
      {!mouse && status.record?.vision_enabled !== false && (
        <div className="runtime-fps">
          {frameRates(status.rates).map(({ label, value }) => (
            <span key={label}>
              {label} <strong>{value}</strong>
            </span>
          ))}
          <span>FPS</span>
        </div>
      )}
    </footer>
  );
}

export function Feedback({ status, logs, run, children, mouseEdition }) {
  if (status.record && (status.record.input_mode === "mouse") !== mouseEdition) {
    return <section className="tuning-panel" {...material("card")}>
      {mouseEdition ? "手柄助手正在运行，请在手柄助手中查看或停止配置。" : "鼠标助手正在运行，请在鼠标助手中查看或停止配置。"}
    </section>;
  }
  if (mouseEdition) {
    const response = (key) => status.mouse_rates?.[key] == null ? "—" :
      status.mouse_rates[key] ? "已校准" : "使用估算";
    return <section className="feedback-panel">
      <div className="sectionhead"><h2>鼠标控制</h2>
        {status.record && <button className="quiet" onClick={logs}><FileText size={15}/>查看运行日志</button>}
      </div>
      <dl className="fps-grid">
        {[
          ["控制频率", "tick_hz", "Hz"],
          ["输入事件频率", "source_event_hz", "Hz"],
          ["控制间隔 P99", "tick_p99_ms", "ms"],
        ].map(([label, key, unit]) => <div key={key} className="fps-card" {...material("card")}>
          <dt>{label}</dt><dd>{status.mouse_rates?.[key]?.toFixed(2) ?? "—"}<small> {unit}</small></dd>
        </div>)}
      </dl>
      <div className="hardware-card" {...material("card")}>
        <div className="row field-row"><span>运行鼠标</span><span className="small muted copyable">{status.record?.mouse_device?.label || status.record?.mouse_device?.name || "—"}</span></div>
        <div className="row field-row"><span>本次运行校准</span>
          <span>腰射 · {response("hip_calibrated")}　开镜 · {response("ads_calibrated")}</span></div>
        <div className="row field-row"><span>紧急退出</span><strong>Ctrl + Alt + F12</strong></div>
      </div>
    </section>;
  }
  const metrics = frameRates(status.rates);
  const translationOnly = status.record?.vision_enabled === false;
  return (
    <section className="feedback-panel">
      <div className="sectionhead">
        <div className="field-label">
          <h2>{translationOnly ? launchModes.gamepad : "识别帧率"}</h2>
          {!translationOnly && (
            <FieldHelp
              field={{
                label: "识别帧率",
                help: "每秒处理的新识别结果数。开镜统计按实体扳机开镜时间计算。暂无有效样本时显示「—」。",
              }}
            />
          )}
        </div>
        <button className="quiet" onClick={logs}>
          <FileText size={15} />
          <span>查看运行日志</span>
        </button>
      </div>

      {!translationOnly && (
        <dl className="fps-grid">
          {metrics.map(({ label, value }) => (
            <div key={label} className="fps-card" {...material("card")}>
              <dt>{label}</dt>
              <dd>
                {value}
                <small> FPS</small>
              </dd>
            </div>
          ))}
        </dl>
      )}

      <div className="hardware-card" {...material("card")}>
        {status.device && (
          <div className="row field-row feedback-controller">
            <span>运行手柄</span>
            <span className="small muted copyable">{status.device}</span>
          </div>
        )}
        {children}
        {(status.initialized || status.fusion || status.device) && (
          <div className="row field-row">
            <span>虚拟手柄</span>
            <span
              className={
                "status-pill " + (status.virtual_connected ? "running" : "")
              }
            >
              {status.virtual_connected ? "已连接" : "未连接"}
            </span>
          </div>
        )}
        {((status.initialized && !translationOnly) || status.fusion) && (
          <div className="row field-row">
            <label htmlFor="fusion-state">识别调试窗口</label>
            <input
              id="fusion-state"
              type="checkbox"
              className="switch"
              checked={!!status.fusion}
              onChange={(event) => {
                const enabled = event.target.checked;
                run("正在切换识别调试窗口…", () => rpc("fusion", { enabled }));
              }}
            />
          </div>
        )}
      </div>

      {status.control_error && (
        <p className="inline-error" role="alert">
          无法读取配置状态。{status.control_error}
        </p>
      )}
    </section>
  );
}
