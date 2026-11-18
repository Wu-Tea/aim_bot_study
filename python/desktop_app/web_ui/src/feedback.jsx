import React from "react";
import { FileText } from "lucide-react";
import { rpc, phases } from "./bridge";
import { FieldHelp } from "./field-help";

export function Feedback({ status, logs, run }) {
  const rates = status.rates;
  const rate = (count, duration) =>
    rates?.[duration]
      ? ((rates[count] * 1e9) / rates[duration]).toFixed(1)
      : "—";
  const metrics = [
    ["平均更新", "vision_frames", "elapsed_ns"],
    ["开镜平均", "aim_frames", "aim_ns"],
    ["近 5 秒开镜", "recent_aim_frames", "recent_aim_ns"],
  ];
  return (
    <>
      <section className="feedback-panel">
        <div className="sectionhead">
          <h2>{status.device || (status.phase === 'stopped' ? '暂无运行数据' : phases[status.phase])}</h2>
          <button className="quiet" onClick={logs}><FileText size={16} />查看运行日志</button>
        </div>
        {rates?.elapsed_ns > 0 && <>
          <div className="field-label">
            <h3>识别更新率</h3>
            <FieldHelp field={{ label: '识别更新率', help: '每秒处理的新识别结果数。开镜统计按实体扳机开镜时间计算。' }} />
          </div>
          <dl className="fps-grid">
            {metrics.map(([label, count, duration]) => (
              <div key={count}><dt>{label}</dt><dd>{rate(count, duration)} <small>FPS</small></dd></div>
            ))}
          </dl>
        </>}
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
