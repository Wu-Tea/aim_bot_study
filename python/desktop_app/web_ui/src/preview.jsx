import { Select } from "./controls";
import React, { useState, useEffect, useRef, useMemo, memo } from "react";
import { rpc } from "./bridge";
import { Dialog } from "radix-ui";
import {
  X,
  Play,
  Pause,
  RotateCcw,
  Crosshair,
  SlidersHorizontal,
  Maximize2,
  Zap,
} from "lucide-react";
import { RangePlot } from "./range-plot";
import { POSES, POSE_ASSETS, referencePoints } from "./pose-assets";
import { material } from "./materials";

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
  const scale = Math.min(
    1,
    ((Math.max(1, viewportWidth - 82) * ratio) / width),
    ((Math.max(1, viewportHeight - 160) * ratio) / height),
  );
  const actualWidth = (width * scale) / ratio;
  return (
    <Dialog.Portal>
      <Dialog.Overlay className="dialog-overlay" />
      <Dialog.Content
        className="dialog-content actual-size-window"
        style={{ "--actual-width": `${actualWidth}px` }}
        {...material("overlay")}
      >
        <Dialog.Title>识别与采集大小</Dialog.Title>
        <Dialog.Description className="sr-only">
          可拖动目标或用方向键调整目标位置。
        </Dialog.Description>
        <Dialog.Close className="icon-button dialog-close" aria-label="关闭实际大小窗口">
          <X size={18} />
        </Dialog.Close>
        {dimensions}
        <RangePlot
          geometry={geometry}
          offset={offset}
          setOffset={move}
          mode={mode}
          width={width}
          height={height}
          disabled={disabled}
          observation
          actualWidth={actualWidth}
        />
        {scale < 1 && <p className="actual-size-scale">显示比例 {(scale * 100).toFixed(1)}%</p>}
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
  const [speed, setSpeed] = useState(100);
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
  const horizontalPlayback = playing && !trackingDemo;
  const requestY = horizontalPlayback ? relOffset[1] : sampleOffset[1];
  const requestX = horizontalPlayback ? 0 : sampleOffset[0];

  const sceneKey = useMemo(
    () => JSON.stringify([valuesJson, mode, height, pose, horizontalPlayback]),
    [valuesJson, mode, height, pose, horizontalPlayback],
  );
  const key = useMemo(() => sceneKey + "/" + requestX + "/" + requestY, [sceneKey, requestX, requestY]);
  const needsSample =
    active &&
    !horizontalPlayback &&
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
        motion: horizontalPlayback,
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
  // Integrate the preview service’s signed stick sample in screen coordinates.
  useEffect(() => {
    if (!detailed || disabled || !active || !ready) return;
    const shouldAnimate = playing || trackingDemo;
    if (!shouldAnimate) return;

    let frame;
    let previous;
    let strafeDir = pose === "run_left" ? -1 : 1;

    const tick = (now) => {
      const geometry = latestGeometry.current;
      if (!geometry) return;
      // Keep the local illustration at the existing 30 fps preview cadence.
      if (previous !== undefined && now - previous < 1000 / 30 - 1) {
        frame = requestAnimationFrame(tick);
        return;
      }
      const dt = previous === undefined ? 0 : Math.min((now - previous) / 1000, 0.05);
      previous = now;

      let [tx, ty] = currentOffset.current;
      let [cx, cy] = currentCrosshair.current;

      // 1. Target motion when playing
      if (playing && dt > 0) {
        const bound = Math.min(geometry.width * 0.42, 340);
        tx += strafeDir * speed * dt;
        if (tx > bound) {
          tx = bound;
          strafeDir = -1;
        } else if (tx < -bound) {
          tx = -bound;
          strafeDir = 1;
        }
        currentOffset.current = [tx, ty];
        setOffset([tx, ty]);
      }

      // 2. Local crosshair movement simulation driven by current profile parameters
      if (trackingDemo && dt > 0) {
        const dx = tx - cx;
        const dy = ty - cy;
        const dist = Math.hypot(dx, dy);
        const admitted = geometry.admission[mode === "acquire" ? "pickup" : "tracking"];
        const activeRadius = mode === "acquire" ? geometry.radius : geometry.follow_radius;
        const inWindow = Math.abs(dx) <= geometry.width / 2 && Math.abs(dy) <= geometry.height / 2;
        if (!playing && (!admitted || !inWindow || dist > activeRadius)) {
          setTrackingDemo(false);
          return;
        }
        if (admitted && inWindow && dist <= activeRadius) {
          const scale = geometry.preview_pixels_per_second * dt;
          const step = (delta, command) => Math.sign(delta) === Math.sign(command)
            ? Math.sign(delta) * Math.min(Math.abs(delta), Math.abs(command) * scale)
            : 0;
          const stepX = step(dx, geometry.stick[0]);
          const stepY = step(dy, -geometry.stick[1]);
          if (!stepX && !stepY) {
            if (!playing && dx === geometry.sampledAt[0] && dy === geometry.sampledAt[1]) {
              setTrackingDemo(false);
              return;
            }
            frame = requestAnimationFrame(tick);
            return;
          }
          cx += stepX;
          cy += stepY;
          currentCrosshair.current = [cx, cy];
          setCrosshair([cx, cy]);
          setTrail((prev) => {
            const next = [...prev.slice(-26), [cx, cy]];
            return next;
          });
        }
      }

      frame = requestAnimationFrame(tick);
    };

    frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, [detailed, playing, trackingDemo, disabled, active, ready, speed, pose, mode]);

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
    setPlaying(false);
    setTrackingDemo(false);
    setOffset(value);
  };
  const changePose = (value) => {
    setPlaying(false);
    setPose(value);
    setPoints(referencePoints(value));
  };

  // One-click Snap Demo: positions crosshair away from target inside pickup ring and tracks in!
  const runSnapDemo = () => {
    const r = geometry ? (mode === "acquire" ? geometry.radius : geometry.follow_radius) : 140;
    const startOffset = Math.min(r * 0.78, (geometry?.width ?? 640) * 0.32);
    setPlaying(false);
    setTrackingDemo(true);
    setCrosshair([-startOffset * 0.5, 18]);
    setOffset([startOffset * 0.5, -14]);
    setTrail([[-startOffset * 0.5, 18]]);
  };

  const resetScene = () => {
    setPlaying(false);
    setTrackingDemo(false);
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
  const stick = horizontalPlayback ? sample?.stick : g?.stick;
  const admitted = g?.admission[mode === "acquire" ? "pickup" : "tracking"];
  const distance = Math.hypot(relOffset[0], relOffset[1]);
  const inCapture = Math.abs(relOffset[0]) <= w / 2 && Math.abs(relOffset[1]) <= h / 2;
  const inside = inCapture && distance <= radius + 1e-8;
  const settled = admitted && inside && distance <= Math.max(2, arrivalRadius);
  const state = !g
    ? "正在计算"
    : !inCapture
      ? "捕捉窗外"
    : !admitted
      ? "尺寸不符"
      : !inside
        ? "范围外"
        : settled
          ? "已到收力范围"
          : `${rangeName}中`;

  const demoHeight = Math.max(radius * 2.8, h, w * 0.75);
  const appliedStick = g?.sceneKey === sceneKey ? (admitted && inside ? stick : [0, 0]) : null;
  const detailSpan = Math.max(g?.body_width ?? 40, g?.body_height ?? 100) * 1.45;

  // Wide 16:9 simulated game viewport so capture window sits naturally inside the simulated screen!
  const stageWidth = focus ? detailSpan * 1.6 : Math.max(1060, w * 1.55);
  const stageHeight = focus ? detailSpan : Math.max(600, h * 1.24);
  const center =
    focus && g
      ? [offset[0] - g.aim[0] + g.body_width / 2, offset[1] - g.aim[1] + g.body_height / 2]
      : [0, 0];

  const setDistance = (next) => {
    setCrosshair([0, 0]);
    setTrail([]);
    move(distance ? relOffset.map((value) => (value / distance) * next) : [next, 0]);
  };

  const dimensions = (
    <dl className="observation-dimensions" aria-label="场景尺寸">
      <div>
        <dt>采集画面</dt>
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
          <div className="compact-force" aria-label="预计摇杆输出">
            <div className="compact-force-row">
              <span>预计摇杆输出</span>
              <span>
                距准星 <strong>{distance.toFixed(1)} px</strong>
              </span>
            </div>
            <div className="force-meters">
              {["横向", "纵向"].map((axis, i) => {
                const pct = appliedStick ? Math.min(100, Math.abs(appliedStick[i]) * 100) : 0;
                return (
                  <div className="force-meter" key={axis}>
                    <div className="force-meter-head">
                      <span>{axis}</span>
                      <strong data-response-axis={i}>
                        {appliedStick ? (appliedStick[i] * 100).toFixed(1) + "%" : "—"}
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
  const stickX = appliedStick ? appliedStick[0] * 100 : null;
  const stickY = appliedStick ? appliedStick[1] * 100 : null;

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
          {/* Full-Bleed Simulated Game Canvas */}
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
              stickVector={appliedStick}
              arrivalRadius={arrivalRadius}
              modelWidth={modelWidth}
              modelHeight={modelHeight}
              onStageClick={(x, y) => {
                setPlaying(false);
                setOffset([x, y]);
              }}
            />
          </div>

          {/* Top-Left Floating HUD: Mode, View, 1:1 Actual Size */}
          <div className="hud-bar hud-top-left">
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
                <option value="overview">完整捕捉窗</option>
                <option value="detail">放大目标</option>
              </Select>
              <Dialog.Trigger asChild>
                <button className="quiet actual-size-trigger" disabled={disabled || !g} title="查看实际像素大小">
                  <Maximize2 size={13} />
                  <span>1:1 实际大小</span>
                </button>
              </Dialog.Trigger>
            </div>
          </div>

          {/* Top-Right Floating Telemetry HUD */}
          <div className="hud-bar hud-top-right">
            <div className="hud-pill hud-telemetry" aria-label="试算结果">
              <span className="scenario-state" data-admitted={!!admitted} data-inside={inside}>
                {pending && !trackingDemo ? "计算中" : state}
              </span>
              <span className="hud-metric">
                距准星 <strong>{distance.toFixed(1)} px</strong>
              </span>
              <span className="hud-metric">
                横向 <strong data-response-axis={0}>{stickX !== null ? stickX.toFixed(1) + "%" : "—"}</strong>
                <span className="hud-mini-bar">
                  <i style={{ width: `${Math.min(100, Math.abs(stickX ?? 0))}%` }} />
                </span>
              </span>
              <span className="hud-metric">
                纵向 <strong data-response-axis={1}>{stickY !== null ? stickY.toFixed(1) + "%" : "—"}</strong>
                <span className="hud-mini-bar">
                  <i style={{ width: `${Math.min(100, Math.abs(stickY ?? 0))}%` }} />
                </span>
              </span>
            </div>
          </div>

          {/* Subtle Ring Legend */}
          <div className="hud-legend" aria-hidden="true">
            <span>
              <i className="lg-capture" />
              捕捉窗口 {g ? `${w}×${h}` : "—"}
            </span>
            <span>
              <i className="lg-ads" />
              定位半径 {g ? `${g.radius.toFixed(0)} px` : "—"}
            </span>
            <span>
              <i className="lg-follow" />
              跟枪半径 {g ? `${g.follow_radius.toFixed(0)} px` : "—"}
            </span>
          </div>

          {/* Bottom Floating Control Dock */}
          <div className="hud-bar hud-bottom">
            <div className="hud-pill">
              <button
                type="button"
                className="primary"
                disabled={disabled || !g || !!error}
                onClick={runSnapDemo}
                title="将目标置于范围边缘，演示当前配置的准星拉枪与稳态过程"
              >
                <Zap size={13} />
                <span>演示准星移动</span>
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
              <button
                type="button"
                className={trackingDemo ? "active-toggle" : "quiet"}
                aria-pressed={trackingDemo}
                onClick={() => {
                  setTrackingDemo((v) => {
                    if (v) {
                      setCrosshair([0, 0]);
                      setTrail([]);
                    }
                    return !v;
                  });
                }}
                title="按当前配置的试算摇杆输出移动准星"
              >
                <Crosshair size={13} />
                <span>准星追踪</span>
              </button>
              <Select
                aria-label="目标移动速度"
                value={speed}
                onChange={(e) => setSpeed(Number(e.target.value))}
              >
                <option value="50">50 px/s</option>
                <option value="100">100 px/s</option>
                <option value="200">200 px/s</option>
              </Select>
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

          {/* Slide-Over Algorithm Logic & Precision Drawer */}
          {drawerOpen && (
            <aside className="logic-drawer" aria-label="算法逻辑与精确控制"
              onKeyDown={(event) => { if (event.key === "Escape") closeDrawer(); }}>
              <div className="logic-drawer-head">
                <h3>算法判定链路</h3>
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
                    <strong>1. 捕捉窗口与模型</strong>
                    <span className="logic-step-badge">{g ? `${w}×${h}` : "—"}</span>
                  </div>
                  <div className="logic-step-detail">
                    模型输入 {modelWidth && modelHeight ? `${modelWidth}×${modelHeight} px` : "未绑定"}
                    {g ? ` · 瞄点 (${g.aim[0].toFixed(1)}, ${g.aim[1].toFixed(1)})` : ""}
                  </div>
                </li>

                <li className="logic-step" data-state={admitted ? "pass" : "warn"}>
                  <div className="logic-step-top">
                    <strong>2. 目标准入判定</strong>
                    <span className="logic-step-badge">
                      {!g ? "计算中" : admitted ? "符合条件" : "尺寸不符"}
                    </span>
                  </div>
                  <div className="logic-step-detail">
                    模拟人物边框 {g ? `${g.body_width.toFixed(1)} × ${g.body_height.toFixed(1)} px` : "—"}
                  </div>
                </li>

                <li className="logic-step" data-state={inside ? "pass" : "warn"}>
                  <div className="logic-step-top">
                    <strong>3. 抓取半径判定</strong>
                    <span className="logic-step-badge">{inside ? "范围内" : "范围外"}</span>
                  </div>
                  <div className="logic-step-detail">
                    距准星 {distance.toFixed(1)} {inside ? "≤" : ">"} {radius.toFixed(1)} px（{rangeName}）
                  </div>
                </li>

                <li className="logic-step" data-state={admitted && inside ? "pass" : undefined}>
                  <div className="logic-step-top">
                    <strong>4. 推杆响应求解</strong>
                    <span className="logic-step-badge">
                      {stickX !== null ? `${stickX.toFixed(1)}% / ${stickY.toFixed(1)}%` : "0%"}
                    </span>
                  </div>
                  <div className="logic-step-detail">
                    抵达半径 {arrivalRadius.toFixed(1)} px · 轨迹按试算输出和预览标定速度绘制。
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
                        setCrosshair([0, 0]);
                        setTrail([]);
                        move(i ? [relOffset[0], v] : [v, relOffset[1]]);
                      }}
                    />
                  ))}
                </div>
              </div>

              <details className="reference-settings" style={{ marginTop: 4 }}>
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

          {error && (
            <div
              className="notice error"
              role="alert"
              style={{ position: "absolute", top: 64, left: 14, right: 14, zIndex: 20 }}
            >
              <span>{error}</span>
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
