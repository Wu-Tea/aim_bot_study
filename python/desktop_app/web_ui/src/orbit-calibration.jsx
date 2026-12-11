import React, { useEffect, useState } from "react";
import { rpc } from "./bridge";

export function OrbitCalibration({ onApply }) {
  const [mode, setMode] = useState("hip");
  const [axis, setAxis] = useState("horizontal");
  const [fov, setFov] = useState("");
  const [ratio, setRatio] = useState("1");
  const [request, setRequest] = useState(null);
  const [result, setResult] = useState(null);
  const [message, setMessage] = useState("");
  const [error, setError] = useState("");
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
          const countdown = Math.ceil(5 - (performance.now() - request.start) / 1000);
          setMessage(countdown > 0 ? `请切回游戏，约 ${countdown} 秒后开始` : "正在识别完整转圈，Esc 可停止");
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

  const valid = Number(fov)>0 && Number(fov)<180 && Number.isFinite(Number(ratio)) && Number(ratio)>0;
  const clear = () => { setResult(null); setMessage(""); setError(""); };
  return <details className="orbit-calibration" onToggle={(e) => {
    if (!e.currentTarget.open && request) { setRequest(null); setMessage("已停止标定"); }
  }}>
    <summary>满杆转圈测量</summary>
    <p>停止助手，在全屏游戏中站定，面向有纹理的静止场景。开始后 5 秒内切回游戏，松开摇杆。开镜测量会同时按住 L2。</p>
    <fieldset disabled={!!request} onChange={clear}>
      <label>测量状态<select value={mode} onChange={(e) => { setMode(e.target.value); setFov(""); }}>
        <option value="hip">腰射</option><option value="ads">开镜</option>
      </select></label>
      <label>视野角方向<select value={axis} onChange={(e) => setAxis(e.target.value)}>
        <option value="horizontal">水平</option><option value="vertical">垂直</option>
      </select></label>
      <label>{mode === "ads" ? "开镜" : "腰射"}实际视野角（°）<input type="number" min="0" max="180" step="any"
        value={fov} onChange={(e) => setFov(e.target.value)} /></label>
      <label>垂直／水平角速度比<input type="number" min="0" step="any" value={ratio}
        onChange={(e) => setRatio(e.target.value)} /></label>
    </fieldset>
    <p>使用当前画面宽高比下的实际 FOV。纵向比值为 1 表示两轴等速，0.8 表示纵向为横向的 80%。</p>
    {request ? <button onClick={() => { setRequest(null); setMessage("已停止标定"); }}>停止测量</button>
      : <button disabled={!valid} onClick={() => {
          clear(); setMessage("请切回游戏");
          setRequest({ start: performance.now(), options: { mode, axis, fov: Number(fov), ratio: Number(ratio) } });
        }}>开始满杆测量</button>}
    {message && <p role="status">{message}</p>}
    {error && <p role="alert">{error}</p>}
    {result && <div>
      <p role="status">每圈 {result.seconds.toFixed(3)} s · {result.width} × {result.height} px · 水平 {Math.round(result.horizontal)} px/s · 垂直推算 {Math.round(result.vertical)} px/s</p>
      <button onClick={() => {
        onApply(mode, Math.round(result.horizontal), Math.round(result.vertical));
        setResult(null); setMessage("已填入当前配置，保存配置后生效");
      }}>填入当前配置</button>
    </div>}
  </details>;
}
