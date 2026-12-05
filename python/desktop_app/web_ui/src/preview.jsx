import { Select } from "./controls";
import React, { useState, useEffect, useRef, useMemo, memo } from "react";
import { rpc } from "./bridge";
import { useCanvasController } from "./use-canvas-controller";
import { Dialog } from "radix-ui";
import { X, Play, Pause, RotateCcw, Crosshair } from "lucide-react";
import { RangePlot } from "./range-plot";
import { POSES, POSE_ASSETS, referencePoints } from "./pose-assets";
import { material } from "./materials";

function pickRandomHeading(state, initial) {
  let angle = 0;
  if (initial) {
    do {
      angle = Math.random() * Math.PI * 2;
    } while (Math.abs(Math.sin(angle)) < 0.35);
  } else {
    const delta = 0.65 + Math.random() * (2.5 - 0.65);
    const sign = Math.random() < 0.5 ? -1 : 1;
    angle = Math.atan2(state.vy, state.vx) + sign * delta;
  }
  state.vx = Math.cos(angle);
  state.vy = Math.sin(angle);
  state.timer = 0.55 + Math.random() * (1.35 - 0.55);
  state.active = true;
}

function sampleStick2D(grid, rx, ry, w, h) {
  if (!grid || !w || !h) return null;
  const { cols, rows, sticks } = grid;
  const fx = Math.max(0, Math.min(cols - 1, (rx / w + 0.5) * (cols - 1)));
  const fy = Math.max(0, Math.min(rows - 1, (ry / h + 0.5) * (rows - 1)));
  const x0 = Math.floor(fx), x1 = Math.min(cols - 1, x0 + 1);
  const y0 = Math.floor(fy), y1 = Math.min(rows - 1, y0 + 1);
  const tx = fx - x0, ty = fy - y0;
  const s00 = sticks[y0 * cols + x0];
  const s10 = sticks[y0 * cols + x1];
  const s01 = sticks[y1 * cols + x0];
  const s11 = sticks[y1 * cols + x1];
  if (!s00 || !s10 || !s01 || !s11) return null;
  const mix = (i) =>
    (s00[i] * (1 - tx) + s10[i] * tx) * (1 - ty) +
    (s01[i] * (1 - tx) + s11[i] * tx) * ty;
  return [mix(0), mix(1)];
}

function ActualSizeDialog({ geometry, dimensions, offset, move, mode, disabled }) {
  const readViewport = () => [window.innerWidth, window.innerHeight, window.devicePixelRatio];
  const [[viewportWidth, viewportHeight, ratio], setViewport] = useState(readViewport);
  useEffect(() => {
    const update = () => setViewport(readViewport());
    const resolution = window.matchMedia(`(resolution: ${ratio}dppx)`);
    window.addEventListener("resize", update);
    resolution.addEventListener("change", update);
    return () => {
      window.removeEventListener("resize", update);
      resolution.removeEventListener("change", update);
    };
  }, [ratio]);
  const { width, height } = geometry;
  const scale = Math.min(1, Math.max(1, viewportWidth - 82) * ratio / width,
    Math.max(1, viewportHeight - 160) * ratio / height);
  const actualWidth = width * scale / ratio;
  return <Dialog.Portal>
    <Dialog.Overlay className="dialog-overlay" />
    <Dialog.Content className="dialog-content actual-size-window" style={{"--actual-width": `${actualWidth}px`}}
      {...material("overlay")}>
      <Dialog.Title>识别与采集大小</Dialog.Title>
      <Dialog.Description className="sr-only">可拖动目标或用方向键调整目标位置。</Dialog.Description>
      <Dialog.Close className="icon-button dialog-close" aria-label="关闭实际大小窗口"><X size={18}/></Dialog.Close>
      {dimensions}
      <RangePlot geometry={geometry} offset={offset} setOffset={move} mode={mode}
        width={width} height={height} disabled={disabled} observation actualWidth={actualWidth} />
      {scale < 1 && <p className="actual-size-scale">显示比例 {(scale * 100).toFixed(1)}%</p>}
    </Dialog.Content>
  </Dialog.Portal>;
}

function OffsetInput({ label, value, limit, onChange }) {
  const [text,setText]=useState(null);
  return <label>{label}<span className="scene-coordinate"><input type="number" step="any"
    min={-limit} max={limit} value={text??Number(value.toFixed(2))}
    onFocus={e=>setText(e.target.value)} onBlur={()=>setText(null)}
    onChange={e=>{
      setText(e.target.value);
      if(Number.isFinite(e.target.valueAsNumber))onChange(e.target.valueAsNumber);
    }}/> px</span></label>;
}

export const Preview = memo(function Preview({
  draft,
  valuesJson,
  modelWidth,
  modelHeight,
  disabled,
  mode,
  setMode,
  active = true,
  detailed = false,
  onOpenDetails,
}) {
  const [height, setHeight] = useState(22);
  const [pose, setPose] = useState("standing");
  const [offset, setOffset] = useState([70, 0]);
  const [crosshair, setCrosshair] = useState([0, 0]);
  const [trail, setTrail] = useState([]);
  const [trackingDemo, setTrackingDemo] = useState(false);

  const [geometry, setGeometry] = useState(null);
  const [error, setError] = useState("");
  const [observing, setObserving] = useState(false);
  const [focus, setFocus] = useState(false);
  const [playing, setPlaying] = useState(false);
  const [cruiseMode, setCruiseMode] = useState("horizontal");
  const [speed, setSpeed] = useState(100);
  const cruiseSpeed = useRef(speed);
  const cruiseModeRef = useRef(cruiseMode);
  const cruiseDirection = useRef(1);
  const randomCruise = useRef({ active: false, vx: 1, vy: 0, timer: 0 });
  const [controllerError, setControllerError] = useState("");
  useEffect(() => { cruiseSpeed.current = speed; }, [speed]);
  useEffect(() => {
    cruiseModeRef.current = cruiseMode;
    if (cruiseMode !== "random") randomCruise.current.active = false;
  }, [cruiseMode]);
  useEffect(() => { cruiseDirection.current = pose === "run_left" ? -1 : 1; }, [pose]);
  const [showPoints, setShowPoints] = useState(false);
  const [points, setPoints] = useState(() => referencePoints("standing"));

  const currentOffset = useRef(offset);
  const currentCrosshair = useRef(crosshair);
  const request = useRef(0);
  currentOffset.current = offset;
  currentCrosshair.current = crosshair;

  const parsedValues = useMemo(() => (valuesJson ? JSON.parse(valuesJson) : {}), [valuesJson]);

  // Relative offset between target aim point and current crosshair
  const relOffset = useMemo(
    () => [offset[0] - crosshair[0], offset[1] - crosshair[1]],
    [offset, crosshair],
  );
  const [sampleOffset, setSampleOffset] = useState(relOffset);
  const cruisePlayback = playing && !trackingDemo;
  const horizontalPlayback = cruisePlayback && cruiseMode === "horizontal";
  const randomPlayback = cruisePlayback && cruiseMode === "random";
  const playbackMotion = !cruisePlayback ? false : randomPlayback ? "2d" : true;
  const requestY = horizontalPlayback ? relOffset[1] : randomPlayback ? 0 : sampleOffset[1];
  const requestX = cruisePlayback ? 0 : sampleOffset[0];

  const sceneKey = useMemo(
    () => JSON.stringify([valuesJson, mode, height, pose]),
    [valuesJson, mode, height, pose],
  );
  const key = useMemo(
    () => [sceneKey, playbackMotion, requestX, requestY].join("/"),
    [sceneKey, playbackMotion, requestX, requestY],
  );
  const needsSample =
    active &&
    !trackingDemo && !cruisePlayback &&
    (relOffset[0] !== sampleOffset[0] || relOffset[1] !== sampleOffset[1]) &&
    (geometry?.key === key || !!error);
  useEffect(() => {
    if (!needsSample) return;
    const timer = setTimeout(
      () => setSampleOffset([currentOffset.current[0] - currentCrosshair.current[0], currentOffset.current[1] - currentCrosshair.current[1]]),
      90,
    );
    return () => clearTimeout(timer);
  }, [needsSample, sampleOffset]);

  useEffect(() => {
    if (!active || geometry?.key === key) return;
    let alive = true;
    const serial = ++request.current;
    const timer = setTimeout(() => {
      const asset = POSE_ASSETS[pose];
      rpc("geometry", {
        values: parsedValues,
        mode,
        height,
        pose,
        offset: [requestX, requestY],
        body_aspect: asset.crop[2] / asset.crop[3],
        motion: playbackMotion,
      })
        .then((g) => {
          if (alive && serial === request.current) {
            setGeometry({ ...g, pose, key, sceneKey, sampledAt: [requestX, requestY] });
            setError("");
          }
        })
        .catch((e) => {
          if (alive && serial === request.current) {
            setGeometry(null);
            setPlaying(false);
            setObserving(false);
            setError(e.message);
          }
        });
    }, serial === 1 || geometry?.sceneKey === sceneKey ? 0 : 60);
    return () => {
      alive = false;
      clearTimeout(timer);
    };
  }, [key, active]);

  const latestGeometry = useRef(geometry);
  latestGeometry.current = geometry;
  const ready = geometry?.sceneKey === sceneKey;
  const [nativeFrame, resetController] = useCanvasController({
    draft, sceneKey, visible: detailed && active && !disabled, running: trackingDemo && ready,
    getScene: () => ({
      target: currentOffset.current, crosshair: currentCrosshair.current,
      size: [geometry.body_width, geometry.body_height], direction: cruiseDirection.current, mode,
    }),
    getSpeed: () => playing ? cruiseSpeed.current : 0,
    getCruiseMode: () => cruiseModeRef.current,
    onFrame: (frame) => {
      cruiseDirection.current = frame.direction;
      currentOffset.current = frame.target;
      currentCrosshair.current = frame.crosshair;
      setOffset(frame.target);
      setCrosshair(frame.crosshair);
      setTrail((points) => [...points.slice(-26), frame.crosshair]);
    },
    onError: (message) => { setTrackingDemo(false); setPlaying(false); setControllerError(message); },
  });
  // Target-only cruise needs neither a controller nor a per-frame bridge request.
  useEffect(() => {
    if (!detailed || disabled || !active || !ready || !playing || trackingDemo) return;
    resetController();
    let frame, previous;
    const tick = (now) => {
      if (previous === undefined) previous = now;
      const dt = (now - previous) / 1000;
      if (dt >= 1 / 60 - .001) {
        previous = now;
        const boundX = Math.min(latestGeometry.current.width * .42, 340);
        const [x, y] = currentOffset.current;
        const stepDt = Math.min(dt, .05);
        if (cruiseModeRef.current === "random") {
          const boundY = Math.min(latestGeometry.current.height * .42, 240);
          const r = randomCruise.current;
          if (!r.active || r.timer <= 0) pickRandomHeading(r, !r.active);
          let nx = x + r.vx * cruiseSpeed.current * stepDt;
          let ny = y + r.vy * cruiseSpeed.current * stepDt;
          r.timer -= stepDt;
          if (nx > boundX) { nx = boundX; r.vx = -Math.abs(r.vx); }
          if (nx < -boundX) { nx = -boundX; r.vx = Math.abs(r.vx); }
          if (ny > boundY) { ny = boundY; r.vy = -Math.abs(r.vy); }
          if (ny < -boundY) { ny = -boundY; r.vy = Math.abs(r.vy); }
          cruiseDirection.current = r.vx < 0 ? -1 : 1;
          currentOffset.current = [nx, ny];
        } else {
          const next = x + cruiseDirection.current * cruiseSpeed.current * stepDt;
          if (next > boundX) cruiseDirection.current = -1;
          if (next < -boundX) cruiseDirection.current = 1;
          currentOffset.current = [Math.max(-boundX, Math.min(boundX, next)), y];
        }
        setOffset(currentOffset.current);
      }
      frame = requestAnimationFrame(tick);
    };
    frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, [detailed, disabled, active, ready, playing, trackingDemo, resetController]);

  useEffect(() => {
    const hide = () => {
      if (document.hidden) { setPlaying(false); setTrackingDemo(false); }
    };
    document.addEventListener("visibilitychange", hide);
    return () => document.removeEventListener("visibilitychange", hide);
  }, []);
  useEffect(() => {
    if (disabled || !active) { setPlaying(false); setTrackingDemo(false); }
  }, [disabled, active]);
  useEffect(() => {
    if (!detailed) {
      setPlaying(false);
      setTrackingDemo(false);
      setCrosshair([0, 0]);
      setTrail([]);
    }
  }, [detailed]);

  const move = (value) => {
    resetController();
    randomCruise.current.active = false;
    setPlaying(false);
    setTrackingDemo(false);
    setOffset(value);
  };
  const changePose = (value) => {
    setPlaying(false);
    setPose(value);
    setPoints(referencePoints(value));
  };

  const toggleTracking = () => {
    setControllerError("");
    setTrackingDemo(!trackingDemo);
  };

  const resetScene = () => {
    resetController();
    setControllerError("");
    setPlaying(false);
    setTrackingDemo(false);
    cruiseDirection.current = pose === "run_left" ? -1 : 1;
    randomCruise.current = { active: false, vx: 1, vy: 0, timer: 0 };
    setCrosshair([0, 0]);
    setOffset([70, 0]);
    setTrail([]);
  };

  const g = geometry;
  const w = g?.width ?? 640;
  const h = g?.height ?? 512;
  const pending = g?.key !== key;
  const radius = g ? (mode === "acquire" ? g.radius : g.follow_radius) : 150;
  const arrivalRadius =
    mode === "acquire"
      ? Number(parsedValues["gamepad.ads.arrival_radius_px"] ?? 0)
      : Number(parsedValues["gamepad.bodylock.arrival_radius_px"] ?? 0);
  const rangeName = mode === "acquire" ? "定位抓取" : "跟枪抓取";
  const sample = g?.samples?.[Math.max(0, Math.min(160, Math.round((relOffset[0] / w + 0.5) * 160)))];
  const stick = horizontalPlayback
    ? sample?.stick
    : randomPlayback
      ? sampleStick2D(g?.samples_2d, relOffset[0], relOffset[1], w, h)
      : g?.stick;
  const admitted = g?.admission[mode === "acquire" ? "pickup" : "tracking"];
  const distance = Math.hypot(relOffset[0], relOffset[1]);
  const inCapture = Math.abs(relOffset[0]) <= w / 2 && Math.abs(relOffset[1]) <= h / 2;
  const inside = inCapture && distance <= radius + 1e-8;
  const settled = admitted && inside && distance <= Math.max(2, arrivalRadius);
  const state = !g
    ? "正在计算"
    : !inCapture
      ? "采集窗外"
    : !admitted
      ? "尺寸不符"
      : !inside
        ? "范围外"
        : settled
          ? "已入减速范围"
          : `${rangeName}中`;

  const demoHeight = Math.max(radius * 2.8, h, w * 0.75);
  const appliedResponse = nativeFrame ? nativeFrame.response :
    !trackingDemo && g?.sceneKey === sceneKey ? (admitted && inside ? stick : [0, 0]) : null;
  const detailSpan=Math.max(g?.body_width??40,g?.body_height??100)*1.35;
  // Keep the overview scale when comparing crops below the default capture size.
  const observationWidth=focus?detailSpan:Math.max(640,w);
  const observationHeight=focus?detailSpan:Math.max(512,h);
  const center=focus&&g?[offset[0]-g.aim[0]+g.body_width/2,offset[1]-g.aim[1]+g.body_height/2]:[0,0];
  const playback = () => (
    <div className="scenario-motion">
      <button type="button" disabled={disabled || !g || !!error}
        aria-pressed={trackingDemo} onClick={toggleTracking}>
        {trackingDemo ? <Pause size={16}/> : <Crosshair size={16}/>}
        {trackingDemo ? "暂停准星移动" : "演示准星移动"}
      </button>
      <button type="button" disabled={disabled || !g || !!error}
        aria-pressed={playing} onClick={() => setPlaying(value => !value)}>
        {playing ? <Pause size={16}/> : <Play size={16}/>}
        {playing ? "暂停巡航" : "目标巡航"}
      </button>
      <Select aria-label="巡航方向" value={cruiseMode} onChange={e => setCruiseMode(e.target.value)}>
        <option value="horizontal">水平巡航</option>
        <option value="random">随机方向</option>
      </Select>
      <label className="scenario-cruise-speed">
        巡航速度
        <input type="range" aria-label="目标巡航速度" min="1" max="400" step="1" value={speed}
          aria-valuetext={speed + " px/s"} onChange={e => setSpeed(Number(e.target.value))}/>
        <span>{speed} px/s</span>
      </label>
      <button className="icon-button quiet" aria-label="复位目标" title="复位目标" onClick={resetScene}>
        <RotateCcw size={16}/>
      </button>
    </div>
  );
  const setDistance = (next) => {
    const delta = distance ? relOffset.map(value => value / distance * next) : [next, 0];
    move([crosshair[0] + delta[0], crosshair[1] + delta[1]]);
  };
  const demoState = trackingDemo
    ? nativeFrame
      ? ({ads_snap: "定位抓取", body_lock: "跟枪抓取", manual: "手动直通"}[nativeFrame.mode] ?? nativeFrame.mode)
        + " · 控制 " + Number(nativeFrame.hz.toFixed(2)) + " Hz"
      : "正在启动试算"
    : pending ? "正在更新计算…" : state;
  const positions=()=><div className="preview-positions">
    {[[0,'准星中心'],[.15,'半径 15%'],[.5,'半径 50%'],[1,'范围边缘']].map(([fraction,label])=><button key={label} disabled={disabled||!g}
      title={`距准星 ${(radius*fraction).toFixed(1)} px`}
      aria-pressed={!!g && Math.abs(distance-radius*fraction)<0.05}
      onClick={()=>setDistance(radius*fraction)}>{label}</button>)}
  </div>;
  const readout=()=><section className="scene-result" aria-label="试算结果">
    <header><h3>试算结果</h3><span className="scenario-state" data-admitted={!!admitted} data-inside={inside}>
      {demoState}</span></header>
    <dl>
      <div><dt>距准星</dt><dd>{distance.toFixed(1)} <small>px</small></dd></div>
      {['横向响应','纵向响应'].map((label,i)=><div key={label}><dt>{label}</dt><dd data-response-axis={i}>
        {!appliedResponse?'—':(appliedResponse[i]*100).toFixed(1)+'%'}</dd></div>)}
    </dl>
  </section>;
  const plot=expanded=><RangePlot geometry={g} offset={offset} setOffset={move} mode={mode}
    width={expanded?observationWidth:demoHeight*4/3} height={expanded?observationHeight:demoHeight}
    center={expanded?center:undefined} disabled={disabled} observation={expanded} detail={expanded&&focus}
    points={expanded&&showPoints?points:null} setPoints={setPoints}
    crosshair={expanded ? crosshair : [0, 0]} trail={expanded ? trail : null}
    response={expanded ? appliedResponse : null}/>;
  const dimensions=<dl className="observation-dimensions" aria-label="场景尺寸">
    <div><dt>采集画面</dt><dd>{g?`${w} × ${h} px`:'—'}</dd></div>
    <div><dt>模型输入</dt><dd>{modelWidth&&modelHeight?`${modelWidth} × ${modelHeight} px`:'未绑定模型'}</dd></div>
    <div><dt>抓取半径</dt><dd>{g?`${radius.toFixed(1)} px`:'—'}</dd></div>
  </dl>;
  const decisions=()=><details className="decision-panel" aria-label="当前规则判断">
    <summary>抓取条件</summary>
    <ol className="decision-list">
      <li><div><strong>模拟人物边框</strong><span>{g?`${g.body_width.toFixed(1)} × ${g.body_height.toFixed(1)} px`:'—'}</span></div></li>
      <li data-pass={!!admitted}><div><strong>目标尺寸</strong><span>{pending?'计算中':admitted?'符合条件':'不符合条件'}</span></div></li>
      <li data-pass={inside}><div><strong>距离 / 半径</strong><span>{distance.toFixed(1)} {inside?'≤':'>'} {radius.toFixed(1)} px</span></div></li>
      <li><div><strong>瞄点相对人物边框左上角</strong><span>{g?`(${g.aim[0].toFixed(1)}, ${g.aim[1].toFixed(1)}) px`:'—'}</span></div></li>
    </ol>
    {nativeFrame && <p className="decision-scope">
      实际推杆 {nativeFrame.stick.map(axis => (axis * 100).toFixed(1) + "%").join(" / ")}
    </p>}
  </details>;
  const details = (
    <fieldset className="observation-controls" disabled={disabled}>
      <div className="scenario-observation-layout">
        <section className="algorithm-stage" {...material("card")} aria-label="预览场景">
          <div className="observation-toolbar">
              <Select aria-label="抓取阶段" value={mode} onChange={e => setMode(e.target.value)}>
                <option value="acquire">定位抓取</option>
                <option value="follow">跟枪抓取</option>
              </Select>
            <div className="observation-actions">
              <Select aria-label="预览视图" value={focus?'detail':'overview'} onChange={e=>setFocus(e.target.value==='detail')}>
                <option value="overview">完整范围</option><option value="detail">放大目标</option>
              </Select>
              <Dialog.Trigger asChild>
                <button className="quiet actual-size-trigger" disabled={disabled||!g}>查看实际大小</button>
              </Dialog.Trigger>
            </div>
          </div>
          {dimensions}
          {plot(true)}
          <div className="observation-legend">
            <span className={mode === 'acquire' ? 'active' : ''}>定位抓取范围{g && mode === 'follow' && ` · ${g.radius.toFixed(1)} px`}</span>
            <span className={mode === 'follow' ? 'active' : ''}>跟枪抓取范围{g && mode === 'acquire' && ` · ${g.follow_radius.toFixed(1)} px`}</span>
          </div>
          {error ? <p className="inline-error" role="alert">{error}</p> : readout()}
          {controllerError && <p className="inline-error" role="alert">{controllerError}</p>}
          {playback()}
          {decisions()}
        </section>
        <div className="scenario-sidebar">
          <section className="scenario-setup" {...material("card")}>
            <h3>目标设置</h3>
            <div className="scene-target-controls">
              <fieldset className="scene-poses">
                <legend>姿态</legend>
                <div>{Object.entries(POSES).map(([id,label])=><label key={id}>
                  <input type="radio" name="scene-pose" value={id} checked={pose===id} onChange={()=>changePose(id)}/>
                  <span>{label}</span>
                </label>)}</div>
              </fieldset>
              <label>目标高度<span>{height}% 画面高度</span>
                <input type="range" min="1" max="90" value={height} aria-label="目标高度" aria-valuetext={height+'% 画面高度'}
                  onChange={e=>{setPlaying(false);setTrackingDemo(false);setHeight(Number(e.target.value));}}/></label>
            </div>
            <h3 className="position-title">相对准星的位置</h3>
            {positions()}
            <div className="preview-options scene-offsets">
              {['水平偏差','垂直偏差'].map((label,i)=><OffsetInput key={label} label={label} value={relOffset[i]}
                limit={(i?h:w)/2} onChange={v=>move(i?[offset[0],crosshair[1]+v]:[crosshair[0]+v,offset[1]])}/>)}
            </div>
            <details className="reference-settings">
              <summary>手动参考点</summary>
              <label className="pose-toggle"><input type="checkbox" checked={showPoints} onChange={e => setShowPoints(e.target.checked)} />显示并调整参考点</label>
              {showPoints && <>
                <p className="note">拖动参考点，或用方向键微调。</p>
                <button className="quiet" onClick={() => setPoints(referencePoints(pose))}>恢复参考点</button>
                <details className="reference-data">
                  <summary>参考点数据</summary>
                  <textarea readOnly aria-label="演示参考点 JSON" value={JSON.stringify({source:'manual-demo-points',pose,coordinate_space:'normalized-body-box',points},null,2)} />
                </details>
              </>}
            </details>
          </section>
        </div>
      </div>
    </fieldset>
  );
  if(!detailed)return <aside className="scenario-preview" {...material("card")}>
    <h2>{rangeName}范围</h2>
    {plot(false)}
    {error ? <p className="inline-error" role="alert">{error}</p> : <div className="compact-force" aria-label="预计辅助输出">
      <span>预计辅助输出</span>
      {["横向","纵向"].map((axis,i)=><span key={axis}>{axis} <strong data-response-axis={i}>
        {appliedResponse ? (appliedResponse[i]*100).toFixed(1)+"%" : "—"}
      </strong></span>)}
    </div>}
    <button className="preview-details-link quiet" onClick={onOpenDetails}>查看详情 <span aria-hidden="true">→</span></button>
  </aside>;
  return <Dialog.Root open={observing} onOpenChange={open=>{
    if(open){setPlaying(false);setTrackingDemo(false);}
    setObserving(open);
  }}>
    <section className="algorithm-workspace">{details}</section>
    {observing && g && <ActualSizeDialog geometry={g} dimensions={dimensions} offset={offset}
      move={move} mode={mode} disabled={disabled} />}
  </Dialog.Root>;
});
