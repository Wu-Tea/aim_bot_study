import React from "react";
import { FileText } from "lucide-react";
import { rpc } from "./bridge";
import { FieldHelp } from "./field-help";

function frameRates(rates) {
  return [
    ["全程平均", "vision_frames", "elapsed_ns"],
    ["开镜平均", "aim_frames", "aim_ns"],
    ["近 5 秒开镜", "recent_aim_frames", "recent_aim_ns"],
  ].map(([label, count, duration]) => ({
    label,
    value: rates?.[duration] > 0 && Number.isFinite(rates[count])
      ? ((rates[count] * 1e9) / rates[duration]).toFixed(1)
      : "—",
  }));
}

export function RuntimeStrip({ status, state, profileName, onOpen }) {
  return (
    <footer className="runtime-strip" aria-label="运行状态与帧率">
      <span className="run-state" role="status">
        <i className={"dot " + (status.record ? "" : "off")} />
        {state}
      </span>
      {profileName && <span className="runtime-profile" title={profileName}>运行配置：{profileName}</span>}
      <button type="button" className="quiet runtime-fps" aria-label="打开运行反馈" onClick={onOpen}>
        {frameRates(status.rates).map(({ label, value }) => (
          <span key={label}>{label} <strong>{value}</strong></span>
        ))}
        <span>FPS</span>
      </button>
    </footer>
  );
}

export function Feedback({ status, logs, run }) {
  const metrics = frameRates(status.rates);
  const waitingForSample = metrics.every(metric => metric.value === "—");
  return (
    <>
      <section className="feedback-panel">
        <div className="sectionhead">
          <div className="field-label">
            <h2>识别帧率</h2>
            <FieldHelp field={{ label: '识别帧率', help: '每秒处理的新识别结果数。开镜统计按实体扳机开镜时间计算。暂无有效样本时显示「—」。' }} />
          </div>
          <button className="quiet" onClick={logs}><FileText size={16} />查看运行日志</button>
        </div>
        <dl className="fps-grid">
          {metrics.map(({ label, value }) => (
            <div key={label}><dt>{label}</dt><dd>{value} <small>FPS</small></dd></div>
          ))}
        </dl>
        {waitingForSample && <p className="small muted fps-message">
          {status.phase === 'stopped' ? '启动配置后开始采样。' : '暂无有效帧率样本。'}
        </p>}
        {status.device && <div className="row field-row">
          <span>运行手柄</span><span className="small muted">{status.device}</span>
        </div>}
        {(status.initialized || status.fusion || status.device) && <div className="row field-row">
          <span>虚拟输出</span><span className="small muted">{status.virtual_connected ? '已连接' : '未连接'}</span>
        </div>}
        {(status.initialized || status.fusion) && <div className="row field-row">
          <label htmlFor="fusion-state">Fusion</label>
          <input id="fusion-state" type="checkbox" className="switch" checked={!!status.fusion}
            onChange={(event) => {
              const enabled = event.target.checked;
              run('正在切换 Fusion…', () => rpc('fusion', { enabled }));
            }}/>
        </div>}
        {status.control_error && <p className="inline-error" role="alert">无法读取配置状态。{status.control_error}</p>}
      </section>
    </>
  );
}
