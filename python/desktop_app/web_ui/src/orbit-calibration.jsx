import React, { useEffect, useRef, useState } from "react";
import { rpc } from "./bridge";
import { ChevronRight, RotateCw, Square, Check } from "lucide-react";
import { Select } from "./controls";

export function OrbitCalibration({ onApply, active }) {
  const [mode, setMode] = useState("hip");
  const [axis, setAxis] = useState("horizontal");
  const [fov, setFov] = useState("");
  const [ratio, setRatio] = useState("1");
  const [request, setRequest] = useState(null);
  const [result, setResult] = useState(null);
  const [message, setMessage] = useState("");
  const [error, setError] = useState("");
  const panel = useRef(null);
  useEffect(() => {
    if ((result || error) && panel.current?.open)
      panel.current.scrollIntoView({ block: "nearest" });
  }, [result, error]);
  useEffect(() => {
    if (!request) return;
    let disposed = false, id, timer;
    const cancel = () => { if (id) rpc("orbit_end", { id }).catch(() => {}); };
    const fail = (reason) => {
      if (!disposed) { setError(reason.message); setMessage(""); setRequest(null); }
    };
    const poll = async () => {
      try {
        const state = await rpc("orbit_poll", { id });
        if (disposed) return;
        if (!state.running) {
          id = null;
          setResult(state.result); setMessage(""); setRequest(null);
        } else {
          const countdown = Math.ceil(5 - state.elapsed);
          setMessage(countdown > 0 ? "请切回游戏，约 " + countdown + " 秒后开始" :
            state.elapsed < 7 ? "正在等待转速稳定，Esc 可停止" :
            "正在核对连续两圈的用时 · " + Math.floor(state.elapsed - 7) + " 秒 · Esc 可停止");
          timer = setTimeout(poll, 350);
        }
      } catch (reason) { fail(reason); }
    };
    rpc("orbit_begin", request.options).then((state) => {
      id = state.id;
      if (disposed) cancel(); else poll();
    }).catch(fail);
    return () => { disposed = true; clearTimeout(timer); cancel(); };
  }, [request]);

  const validFov = Number(fov) > 0 && Number(fov) < 180;
  const validRatio = Number.isFinite(Number(ratio)) && Number(ratio) > 0;
  const label = mode === "ads" ? "开镜" : "腰射";
  const clear = () => { setResult(null); setMessage(""); setError(""); };
  const stop = () => { setRequest(null); setMessage("已停止测量"); };
  const start = () => {
    clear();
    setMessage("正在准备测量，请切回游戏");
    setRequest({ options: { mode, axis, fov: Number(fov), ratio: Number(ratio) } });
  };
  return <details ref={panel} className="disclosure orbit-calibration" onToggle={(e) => {
    if (e.currentTarget.open) e.currentTarget.scrollIntoView({ block: "nearest" });
    else if (request) stop();
  }}>
    <summary>
      <RotateCw size={16} />
      <span className="disclosure-name">360° 满杆测速</span>
      <span className="small muted">{request ? "测量中" : result ? "待填入草稿" : "自动识别连续两圈"}</span>
      <ChevronRight className="disclosure-chevron" size={16} />
    </summary>
    <div className="inside">
      <fieldset disabled={!!request} onChange={clear} className="orbit-options">
        <legend className="sr-only">测量条件</legend>
        <div className="stack">
          <label htmlFor="orbit-mode">测量状态</label>
          <Select id="orbit-mode" value={mode} onChange={(e) => { setMode(e.target.value); setFov(""); }}>
            <option value="hip">腰射</option><option value="ads">开镜</option>
          </Select>
        </div>
        <div className="stack">
          <label htmlFor="orbit-axis">视野角方向</label>
          <Select id="orbit-axis" value={axis} onChange={(e) => { setAxis(e.target.value); setFov(""); }}>
            <option value="horizontal">水平</option><option value="vertical">垂直</option>
          </Select>
        </div>
        <div className="stack">
          <label htmlFor="orbit-fov">{label}实际视野角</label>
          <span className="number"><input id="orbit-fov" type="number" min="0" max="180" step="any"
            aria-invalid={!!fov && !validFov} placeholder="填写角度"
            value={fov} onChange={(e) => setFov(e.target.value)} /><span>°</span></span>
        </div>
        <div className="stack">
          <label htmlFor="orbit-ratio">垂直 / 水平转速</label>
          <span className="number"><input id="orbit-ratio" type="number" min="0" step="any" value={ratio}
            aria-invalid={!validRatio} onChange={(e) => setRatio(e.target.value)} /><span>倍</span></span>
        </div>
      </fieldset>
      <p className="small muted">按当前画面比例填写{label}的{axis === "horizontal" ? "水平" : "垂直"}视野角。
        只实测水平转动，垂直速度按比例推算，等速填 1。</p>
      {((!!fov && !validFov) || !validRatio) &&
        <p role="alert" className="inline-error">{!validRatio ? "垂直与水平转速之比必须大于 0。" : "视野角必须大于 0° 且小于 180°。"}</p>}
      {result && <dl className="orbit-results" role="status">
        {[
          ["每圈用时", result.seconds.toFixed(3) + " s"],
          ["水平角速度", (360 / result.seconds).toFixed(1) + " °/s"],
          ["水平响应", Math.round(result.horizontal) + " px/s"],
          ["垂直推算", Math.round(result.vertical) + " px/s"],
        ].map(([title, value]) => <div key={title}><dt>{title}</dt><dd>{value}</dd></div>)}
      </dl>}
      <div className="orbit-actions">
        <div className="small muted" role="status">
          {error ? <span role="alert" className="inline-error">{error}</span> :
            result ? label + " · " + result.width + " × " + result.height + " px" :
            message || (active ? "请先停止运行中的配置。" :
            "在全屏游戏中面向纹理清晰的静止场景。开始后 5 秒内切回游戏并松开摇杆。" +
              (mode === "ads" ? "测量时自动按住 L2。" : "按 Esc 停止。"))}
        </div>
        {request ? <button onClick={stop}><Square size={13}/>停止测量</button> :
          <button className={result ? "quiet" : "primary"} disabled={active || !validFov || !validRatio} onClick={start}>
            <RotateCw size={14}/>{result || error ? "重新测量" : "开始测量"}
          </button>}
        {result && <button className="primary" onClick={() => {
          onApply(mode, Math.round(result.horizontal), Math.round(result.vertical));
          setResult(null); setMessage("已填入" + label + "水平和垂直响应，保存配置后生效。");
        }}><Check size={15}/>填入{label}草稿</button>}
      </div>
    </div>
  </details>;
}
