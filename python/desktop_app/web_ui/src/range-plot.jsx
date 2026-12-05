import React, { useId, useRef } from "react";
import { TargetSilhouette } from "./target-silhouette";

// Coordinates stay in capture pixels, independently of the rendered size or DPI.
export function RangePlot({ geometry: g, offset, setOffset, mode, width, height, disabled, observation = false, center=[0,0], detail=false, points, setPoints, actualWidth, crosshair = [0, 0], trail, response }) {
  const pattern = useId();
  const drag = useRef(null);
  const interactive = !disabled && !!g;
  const actualSize = actualWidth !== undefined;
  const localPoint = (event) => {
    const svg = event.currentTarget;
    const point = svg.createSVGPoint();
    point.x = event.clientX;
    point.y = event.clientY;
    return point.matrixTransform(svg.getScreenCTM().inverse());
  };
  const move = (x, y) => setOffset([
    Math.max(-g.width / 2, Math.min(g.width / 2, x)),
    Math.max(-g.height / 2, Math.min(g.height / 2, y)),
  ]);
  const end = (event) => {
    if (drag.current?.pointerId !== event.pointerId) return;
    drag.current = null;
    delete event.currentTarget.dataset.dragging;
  };
  const [cx, cy] = crosshair;
  const inView = Math.abs(offset[0]-center[0]) <= width / 2 && Math.abs(offset[1]-center[1]) <= height / 2;
  const crosshairInView = Math.abs(cx-center[0]) <= width / 2 && Math.abs(cy-center[1]) <= height / 2;
  const outsideCapture = g && (Math.abs(offset[0]-cx) > g.width / 2 || Math.abs(offset[1]-cy) > g.height / 2);
  return (
    <div
      className={actualSize ? "observation-surface actual-size-surface" : observation ? "observation-surface" : "preview-surface"}
      style={observation ? { "--plot-ratio": width / height, aspectRatio: width / height, width: actualWidth } : undefined}
    >
      <svg
        viewBox={`${center[0]-width / 2} ${center[1]-height / 2} ${width} ${height}`}
        preserveAspectRatio="xMidYMid meet"
        role={interactive ? "group" : "img"}
        aria-label={interactive ? "抓取范围，可拖动人物或用方向键微调" : "准星、目标与抓取范围示意"}
        tabIndex={interactive ? 0 : undefined}
        onPointerDown={(event) => {
          if (!interactive || event.button !== 0 || drag.current) return;
          if (actualSize && !event.target.closest("[data-target-position], [data-target], [data-target-hit]")) return;
          drag.current = { pointerId: event.pointerId, start: localPoint(event), offset: [...offset], matrix:event.currentTarget.getScreenCTM().inverse() };
          event.currentTarget.dataset.dragging = "true";
          event.currentTarget.setPointerCapture(event.pointerId);
        }}
        onPointerMove={(event) => {
          const current = drag.current;
          if (!interactive || !current || event.pointerId !== current.pointerId) return;
          const point = new DOMPoint(event.clientX,event.clientY).matrixTransform(current.matrix);
          move(current.offset[0] + point.x - current.start.x, current.offset[1] + point.y - current.start.y);
        }}
        onPointerUp={end}
        onPointerCancel={end}
        onLostPointerCapture={end}
        onKeyDown={(event) => {
          if (!interactive) return;
          const delta = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key];
          if (!delta) return;
          event.preventDefault();
          const step = event.shiftKey ? 10 : 1;
          move(offset[0] + delta[0] * step, offset[1] + delta[1] * step);
        }}
      >
        <defs>
          <pattern id={pattern} width="28" height="28" patternUnits="userSpaceOnUse">
            <circle cx="1" cy="1" r="1" fill="var(--line)" />
          </pattern>
        </defs>
        <rect x={center[0]-width / 2} y={center[1]-height / 2} width={width} height={height} fill={`url(#${pattern})`} />
        {g && <>
          {observation&&!actualSize&&<rect className="observation-capture-frame" x={cx-g.width / 2} y={cy-g.height / 2} width={g.width} height={g.height}
            fill="none" stroke="var(--muted)" strokeOpacity="0.65" strokeDasharray="5 7" vectorEffect="non-scaling-stroke" />}
          {[["radius", "acquire"], ["follow_radius", "follow"]].map(([key, stage]) => ((observation && !actualSize) || stage === mode) && (
            <circle key={key} data-range={stage} cx={cx} cy={cy} r={g[key]} fill="none"
              stroke={stage === mode ? "var(--accent)" : "var(--muted)"}
              strokeWidth={stage === mode ? 1.5 : 0.5} vectorEffect="non-scaling-stroke"
              strokeDasharray={stage === mode ? "7 7" : "2 8"} />
          ))}
          <g data-target-position="true" transform={`translate(${offset[0]},${offset[1]})`}>
            <TargetSilhouette geometry={g} points={points} setPoints={setPoints} disabled={disabled}
              stopMotion={()=>setOffset(offset)} />
          </g>
          <path d={`M${cx} ${cy}L${offset.join(" ")}`} stroke="var(--muted)" strokeDasharray="4 6" vectorEffect="non-scaling-stroke" />
          {actualSize && <circle data-target-hit="true" cx={offset[0]} cy={offset[1]} r="12" fill="transparent" />}
          <circle data-target="true" cx={offset[0]} cy={offset[1]} r={Math.min(6,width/65)} fill="var(--accent)" />
          {trail?.length > 1 && <polyline points={trail.map(point => point.join(",")).join(" ")}
            fill="none" stroke="var(--success)" strokeOpacity="0.55" strokeWidth="2" vectorEffect="non-scaling-stroke"/>}
          {response && Math.hypot(...response) > .01 && <line x1={cx} y1={cy}
            x2={cx+response[0]*120} y2={cy-response[1]*120} stroke="var(--success)"
            strokeWidth="2" strokeLinecap="round" vectorEffect="non-scaling-stroke"/>}
          <path transform={`translate(${cx},${cy})`} data-crosshair="true" d="M-12 0H12M0-12V12" stroke="var(--ink)" strokeWidth="1.5" vectorEffect="non-scaling-stroke" />
        </>}
      </svg>
      {observation && g && inView && <span className="preview-target-label" style={{
        left: `clamp(0px, calc(${50 + (offset[0]-center[0]) / width * 100}% + 10px), calc(100% - 36px))`,
        top: `clamp(0px, calc(${50 + (offset[1]-center[1]) / height * 100}% - 20px), calc(100% - 18px))`,
      }}>瞄点</span>}
      {observation && !detail && <span className="observation-center-label">准星</span>}
      {observation && outsideCapture ? <span className="observation-outside">瞄点在采集范围外</span>
        : detail && !crosshairInView && <span className="observation-outside">局部放大 · 准星在画面外</span>}
    </div>
  );
}
