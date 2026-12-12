import { Select } from "./controls";
import React, { useState, useEffect, useRef, useMemo, useCallback, memo } from "react";
import { rpc } from "./bridge";
import { useCanvasController } from "./use-canvas-controller";
import { Dialog } from "radix-ui";
import {
  X,
  Play,
  Pause,
  RotateCcw,
  Crosshair,
  SlidersHorizontal,
  Maximize2,
} from "lucide-react";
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
  const [ratio, setRatio] = useState(window.devicePixelRatio);
  const [available, setAvailable] = useState(null);
  // Observe the space left by the title and dimensions, including wrapped labels.
  const measurePlot = useCallback((element) => {
    const observer = new ResizeObserver(([entry]) => setAvailable(entry.contentRect));
    observer.observe(element);
    return () => observer.disconnect();
  }, []);
  useEffect(() => {
    const update = () => setRatio(window.devicePixelRatio);
    const resolution = window.matchMedia(`(resolution: ${ratio}dppx)`);
    resolution.addEventListener("change", update);
    return () => resolution.removeEventListener("change", update);
  }, [ratio]);
  const { width, height } = geometry;
  const scale = available
    ? Math.min(1, available.width * ratio / width, available.height * ratio / height)
    : 1;
  return (
    <Dialog.Portal>
      <Dialog.Overlay className="dialog-overlay" />
      <Dialog.Content
        className="dialog-content actual-size-window"
        style={{ "--actual-width": `${width / ratio}px`, "--actual-height": `${height / ratio}px` }}
        {...material("overlay")}
      >
        <div className="actual-size-header">
          <Dialog.Title>识别与采集大小</Dialog.Title>
          {scale < 0.9999 && <span className="actual-size-scale">显示比例 {(scale * 100).toFixed(1)}%</span>}
        </div>
        <Dialog.Description className="sr-only">
          可拖动目标或用方向键调整目标位置。
        </Dialog.Description>
        <Dialog.Close className="icon-button dialog-close" aria-label="关闭实际大小窗口">
          <X size={18} />
        </Dialog.Close>
        {dimensions}
        <div className="actual-size-viewport" ref={measurePlot}>
          <RangePlot
            geometry={geometry}
            offset={offset}
            setOffset={move}
            mode={mode}
            width={width}
            height={height}
            disabled={disabled}
            observation
            actualWidth={width * scale / ratio}
          />
        </div>
      </Dialog.Content>
    </Dialog.Portal>
  );
}

function OffsetInput({ label, value, limit, onChange }) {
  const [text, setText] = useState(null);
  return (
    <label>
      {label}
      <span className="scene-coordinate">
        <input
          type="number"
          step="any"
          min={-limit}
          max={limit}
          value={text ?? Number(value.toFixed(2))}
          onFocus={(e) => setText(e.target.value)}
          onBlur={() => setText(null)}
          onChange={(e) => {
            setText(e.target.value);
            if (Number.isFinite(e.target.valueAsNumber)) onChange(e.target.valueAsNumber);
          }}
        />
        px
      </span>
    </label>
  );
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
  const [offset, setOffset] = useState([96, -12]);
  const [crosshair, setCrosshair] = useState([0, 0]);
  const [trail, setTrail] = useState([]);
  const [trackingDemo, setTrackingDemo] = useState(false);
  const [drawerOpen, setDrawerOpen] = useState(false);
  const drawerToggle = useRef(null);
  const closeDrawer = () => {
    setDrawerOpen(false);
    drawerToggle.current?.focus();
  };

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
    const loadGeometry = () => {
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
    };
    let timer;
    if (serial === 1 || geometry?.sceneKey === sceneKey) loadGeometry();
    else timer = setTimeout(loadGeometry, 60);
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
    setOffset([96, -12]);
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
  const detailSpan = Math.max(g?.body_width ?? 40, g?.body_height ?? 100) * 1.45;

  // Keep the overview scale stable for captures up to the default 640 × 512,
  // even when height is the limiting dimension of the available plot.
  const stageWidth = focus ? detailSpan * 1.6 : Math.max(1060, w * 1.55);
  const stageHeight = focus ? detailSpan : Math.max(512, h) * 1.24;
  const center =
    focus && g
      ? [offset[0] - g.aim[0] + g.body_width / 2, offset[1] - g.aim[1] + g.body_height / 2]
      : [0, 0];

  const setDistance = (next) => {
    const delta = distance ? relOffset.map((value) => (value / distance) * next) : [next, 0];
    move([crosshair[0] + delta[0], crosshair[1] + delta[1]]);
  };

  const dimensions = (
    <dl className="observation-dimensions" aria-label="场景尺寸">
      <div>
        <dt>采集窗口</dt>
        <dd>{g ? `${w} × ${h} px` : "—"}</dd>
      </div>
      <div>
        <dt>模型输入</dt>
        <dd>{modelWidth && modelHeight ? `${modelWidth} × ${modelHeight} px` : "未绑定模型"}</dd>
      </div>
      <div>
        <dt>抓取半径</dt>
        <dd>{g ? `${radius.toFixed(1)} px` : "—"}</dd>
      </div>
    </dl>
  );

  // ── Compact Preview Card (shown in 行为设置 -> 目标规则) ──────────────────
  if (!detailed) {
    return (
      <aside className="scenario-preview" {...material("card")}>
        <div className="preview-header">
          <div className="tuning-panel-header" style={{ marginBottom: 0 }}>
            <h2>{rangeName}范围</h2>
          </div>
          <span className="scenario-state" data-admitted={!!admitted} data-inside={inside}>
            {pending ? "计算中" : state}
          </span>
        </div>
        <RangePlot
          geometry={g}
          offset={offset}
          setOffset={move}
          mode={mode}
          width={(demoHeight * 4) / 3}
          height={demoHeight}
          disabled={disabled}
          observation={false}
        />
        {error ? (
          <p className="inline-error" role="alert">
            {error}
          </p>
        ) : (
          <div className="compact-force" aria-label="预计辅助输出">
            <div className="compact-force-row">
              <span>预计辅助输出</span>
              <span>
                距准星 <strong>{distance.toFixed(1)} px</strong>
              </span>
            </div>
            <div className="force-meters">
              {["横向", "纵向"].map((axis, i) => {
                const pct = appliedResponse ? Math.min(100, Math.abs(appliedResponse[i]) * 100) : 0;
                return (
                  <div className="force-meter" key={axis}>
                    <div className="force-meter-head">
                      <span>{axis}</span>
                      <strong data-response-axis={i}>
                        {appliedResponse ? (appliedResponse[i] * 100).toFixed(1) + "%" : "—"}
                      </strong>
                    </div>
                    <div className="force-bar">
                      <div className="force-bar-fill" style={{ width: `${pct}%` }} />
                    </div>
                  </div>
                );
              })}
            </div>
          </div>
        )}
        <button className="preview-details-link quiet" onClick={onOpenDetails}>
          <span>进入场景试算</span>
          <span aria-hidden="true">→</span>
        </button>
      </aside>
    );
  }

  // ── Full-Stage Interactive Scenario Simulator (场景试算) ─────────────────
  const responseX = appliedResponse ? appliedResponse[0] * 100 : null;
  const responseY = appliedResponse ? appliedResponse[1] * 100 : null;

  return (
    <Dialog.Root
      open={observing}
      onOpenChange={(open) => {
        if (open) { setPlaying(false); setTrackingDemo(false); }
        setObserving(open);
      }}
    >
      <fieldset className="observation-controls" disabled={disabled}>
        <section className="scenario-stage-shell" aria-label="场景试算模拟画面">
          {/* Canvas and controls share the available workspace. */}
          <div className="scenario-canvas-wrap">
            <RangePlot
              geometry={g}
              offset={offset}
              setOffset={move}
              mode={mode}
              width={stageWidth}
              height={stageHeight}
              center={center}
              disabled={disabled}
              observation
              detail={focus}
              points={showPoints ? points : null}
              setPoints={setPoints}
              crosshairPos={crosshair}
              trail={trail}
              responseVector={appliedResponse}
              arrivalRadius={arrivalRadius}
              onStageClick={(x, y) => move([x, y])}
            />
          </div>

          <div className="hud-bar hud-top">
            <div className="hud-pill">
              <Select aria-label="抓取阶段" value={mode} onChange={(e) => setMode(e.target.value)}>
                <option value="acquire">定位抓取</option>
                <option value="follow">跟枪抓取</option>
              </Select>
              <Select
                aria-label="预览视图"
                value={focus ? "detail" : "overview"}
                onChange={(e) => setFocus(e.target.value === "detail")}
              >
                <option value="overview">完整采集窗</option>
                <option value="detail">放大目标</option>
              </Select>
              <Dialog.Trigger asChild>
                <button className="quiet actual-size-trigger" disabled={disabled || !g} title="查看实际像素大小">
                  <Maximize2 size={13} />
                  <span>1:1 实际大小</span>
                </button>
              </Dialog.Trigger>
            </div>
            <div className="hud-pill hud-telemetry" aria-label="试算结果">
              <span className="scenario-state" data-admitted={!!admitted} data-inside={inside}>
                {trackingDemo
                  ? nativeFrame ? ({ ads_snap: "定位抓取", body_lock: "跟枪抓取", manual: "手动直通" }[nativeFrame.mode] ?? nativeFrame.mode) + " · 控制 " + Number(nativeFrame.hz.toFixed(2)) + " Hz" : "正在启动试算"
                  : pending ? "计算中" : state}
              </span>
              <span className="hud-metric">
                距准星 <strong>{distance.toFixed(1)} px</strong>
              </span>
              <span className="hud-metric">
                横向响应 <strong data-response-axis={0}>{responseX !== null ? responseX.toFixed(1) + "%" : "—"}</strong>
                <span className="hud-mini-bar">
                  <i style={{ width: `${Math.min(100, Math.abs(responseX ?? 0))}%` }} />
                </span>
              </span>
              <span className="hud-metric">
                纵向响应 <strong data-response-axis={1}>{responseY !== null ? responseY.toFixed(1) + "%" : "—"}</strong>
                <span className="hud-mini-bar">
                  <i style={{ width: `${Math.min(100, Math.abs(responseY ?? 0))}%` }} />
                </span>
              </span>
            </div>
          </div>

          {/* Subtle Ring Legend */}
          <div className="hud-legend">
            <span>
              <i className="lg-capture" />
              采集窗口 {g ? `${w}×${h}` : "—"}
            </span>
            {modelWidth && modelHeight ? <span>模型输入 {modelWidth}×{modelHeight}</span> : null}
            <span>
              <i className="lg-ads" />
              定位半径 {g ? `${g.radius.toFixed(0)} px` : "—"}
            </span>
            <span>
              <i className="lg-follow" />
              跟枪半径 {g ? `${g.follow_radius.toFixed(0)} px` : "—"}
            </span>
          </div>

          {/* Playback controls */}
          <div className="hud-bar hud-bottom">
            <div className="hud-pill">
              <button
                type="button"
                className="primary"
                disabled={disabled || !g || !!error}
                aria-pressed={trackingDemo}
                onClick={toggleTracking}
                title="从当前准星位置追踪画布中的目标"
              >
                {trackingDemo ? <Pause size={13} /> : <Crosshair size={13} />}
                <span>{trackingDemo ? "暂停准星移动" : "演示准星移动"}</span>
              </button>
              <button
                type="button"
                disabled={disabled || !g || !!error}
                aria-pressed={playing}
                onClick={() => setPlaying((v) => !v)}
              >
                {playing ? <Pause size={13} /> : <Play size={13} />}
                <span>{playing ? "暂停巡航" : "目标巡航"}</span>
              </button>
              <Select
                aria-label="巡航方向"
                value={cruiseMode}
                onChange={(e) => setCruiseMode(e.target.value)}
              >
                <option value="horizontal">水平巡航</option>
                <option value="random">随机方向</option>
              </Select>
              <label className="hud-speed">
                巡航速度
                <input type="range" aria-label="目标巡航速度" min="1" max="400" step="1"
                  value={speed} aria-valuetext={`${speed} px/s`}
                  onChange={(e) => setSpeed(Number(e.target.value))} />
                <span>{speed} px/s</span>
              </label>
              <button
                type="button"
                className="icon-button quiet"
                aria-label="复位目标"
                title="复位目标与准星"
                onClick={resetScene}
              >
                <RotateCcw size={13} />
              </button>
            </div>

            <div className="hud-pill">
              <button
                type="button"
                className={drawerOpen ? "active-toggle" : "quiet"}
                aria-expanded={drawerOpen}
                ref={drawerToggle}
                onClick={() => setDrawerOpen((v) => !v)}
              >
                <SlidersHorizontal size={13} />
                <span>算法逻辑</span>
              </button>
            </div>
          </div>

          {/* Algorithm details and precision controls */}
          {drawerOpen && (
            <aside className="logic-drawer" aria-label="算法逻辑与精确控制"
              onKeyDown={(event) => { if (event.key === "Escape") closeDrawer(); }}>
              <div className="logic-drawer-head">
                <h3>抓取过程</h3>
                <button
                  type="button"
                  className="icon-button quiet"
                  aria-label="关闭算法面板"
                  onClick={closeDrawer}
                >
                  <X size={15} />
                </button>
              </div>

              <div className="scene-target-options" aria-label="目标设置">
              <div className="hud-poses" role="group" aria-label="目标姿态">
                {Object.entries(POSES).map(([id, label]) => (
                  <button
                    key={id}
                    data-pose={id}
                    type="button"
                    aria-pressed={pose === id}
                    onClick={() => changePose(id)}
                  >
                    {label}
                  </button>
                ))}
              </div>
              <label className="hud-height-slider">
                <span>高度</span>
                <input
                  type="range"
                  min="1"
                  max="90"
                  value={height}
                  aria-label="目标高度"
                  aria-valuetext={height + "% 画面高度"}
                  onChange={(e) => {
                    setPlaying(false);
                    setHeight(Number(e.target.value));
                  }}
                />
                <strong>{height}%</strong>
              </label>
              </div>
              <ol className="logic-pipeline">
                <li className="logic-step" data-state={g && inCapture ? "pass" : "warn"}>
                  <div className="logic-step-top">
                    <strong>1. 采集窗口与模型</strong>
                    <span className="logic-step-badge">{g ? `${w}×${h}` : "—"}</span>
                  </div>
                  <div className="logic-step-detail">
                    模型输入 {modelWidth && modelHeight ? `${modelWidth}×${modelHeight} px` : "未绑定"}
                    {g ? ` · 瞄点距框左上角 (${g.aim[0].toFixed(1)}, ${g.aim[1].toFixed(1)}) px` : ""}
                  </div>
                </li>

                <li className="logic-step" data-state={admitted ? "pass" : "warn"}>
                  <div className="logic-step-top">
                    <strong>2. 人物框尺寸</strong>
                    <span className="logic-step-badge">
                      {!g ? "计算中" : admitted ? "符合条件" : "尺寸不符"}
                    </span>
                  </div>
                  <div className="logic-step-detail">
                    模拟人物框 {g ? `${g.body_width.toFixed(1)} × ${g.body_height.toFixed(1)} px` : "—"}
                    {draft?.values["runtime.vision.enemy_cue_enabled"] ? " · 模拟敌方标识已识别" : " · 敌方标识识别已关闭"}
                  </div>
                </li>

                <li className="logic-step" data-state={inside ? "pass" : "warn"}>
                  <div className="logic-step-top">
                    <strong>3. 瞄点是否在抓取范围内</strong>
                    <span className="logic-step-badge">{inside ? "范围内" : "范围外"}</span>
                  </div>
                  <div className="logic-step-detail">
                    距准星 {distance.toFixed(1)} {inside ? "≤" : ">"} {radius.toFixed(1)} px（{rangeName}）
                  </div>
                </li>

                <li className="logic-step" data-state={admitted && inside ? "pass" : undefined}>
                  <div className="logic-step-top">
                    <strong>4. 镜头响应（占曲线满速）</strong>
                    <span className="logic-step-badge">
                      {responseX !== null ? `${responseX.toFixed(1)}% / ${responseY.toFixed(1)}%` : "—"}
                    </span>
                  </div>
                  <div className="logic-step-detail">
                    近点减速范围 {arrivalRadius.toFixed(1)} px
                    {nativeFrame && (
                      <>
                        <div>辅助请求 {nativeFrame.assist.map((axis) => (axis * 100).toFixed(1) + "%").join(" / ")}</div>
                        <div>推杆行程 {nativeFrame.stick.map((axis) => (axis * 100).toFixed(1) + "%").join(" / ")}</div>
                      </>
                    )}
                  </div>
                </li>
              </ol>

              <div className="drawer-section">
                <h4>快捷位置</h4>
                <div className="preview-positions">
                  {[
                    [0, "准星中心"],
                    [0.15, "半径 15%"],
                    [0.5, "半径 50%"],
                    [1, "范围边缘"],
                  ].map(([fraction, label]) => (
                    <button
                      key={label}
                      type="button"
                      disabled={disabled || !g}
                      title={`距准星 ${(radius * fraction).toFixed(1)} px`}
                      aria-pressed={!!g && Math.abs(distance - radius * fraction) < 0.5}
                      onClick={() => setDistance(radius * fraction)}
                    >
                      {label}
                    </button>
                  ))}
                </div>
                <div className="preview-options scene-offsets">
                  {["水平偏差", "垂直偏差"].map((label, i) => (
                    <OffsetInput
                      key={label}
                      label={label}
                      value={relOffset[i]}
                      limit={(i ? h : w) / 2}
                      onChange={(v) => {
                        move(i ? [offset[0], crosshair[1] + v] : [crosshair[0] + v, offset[1]]);
                      }}
                    />
                  ))}
                </div>
              </div>

              <details className="reference-settings">
                <summary>手动参考点</summary>
                <label className="pose-toggle">
                  <input
                    type="checkbox"
                    checked={showPoints}
                    onChange={(e) => setShowPoints(e.target.checked)}
                  />
                  显示并调整参考点
                </label>
                {showPoints && (
                  <>
                    <p className="note">拖动参考点，或用方向键微调。</p>
                    <button
                      type="button"
                      className="quiet"
                      onClick={() => setPoints(referencePoints(pose))}
                    >
                      恢复参考点
                    </button>
                    <details className="reference-data">
                      <summary>参考点数据</summary>
                      <textarea
                        readOnly
                        aria-label="演示参考点 JSON"
                        value={JSON.stringify(
                          {
                            source: "manual-demo-points",
                            pose,
                            coordinate_space: "normalized-body-box",
                            points,
                          },
                          null,
                          2,
                        )}
                      />
                    </details>
                  </>
                )}
              </details>
            </aside>
          )}

          {(controllerError || error) && (
            <div className="notice error" role="alert">
              <span>{controllerError || error}</span>
            </div>
          )}
        </section>
      </fieldset>

      {observing && g && (
        <ActualSizeDialog
          geometry={g}
          dimensions={dimensions}
          offset={relOffset}
          move={(next) => {
            setCrosshair([0, 0]);
            move(next);
          }}
          mode={mode}
          disabled={disabled}
        />
      )}
    </Dialog.Root>
  );
});
