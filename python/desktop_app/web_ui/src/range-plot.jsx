import React, { useId, useRef } from "react";
import { TargetSilhouette } from "./target-silhouette";

// Coordinates stay in capture pixels, independently of the rendered size or DPI.
export function RangePlot({
  geometry: g,
  offset,
  setOffset,
  mode,
  width,
  height,
  disabled,
  observation = false,
  center = [0, 0],
  detail = false,
  points,
  setPoints,
  actualWidth,
  crosshairPos = [0, 0],
  trail = null,
  responseVector = null,
  arrivalRadius = 0,
  modelWidth = null,
  modelHeight = null,
  onStageClick = null,
}) {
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

  const move = (x, y) => {
    const maxW = observation && !actualSize ? width * 0.48 : g.width / 2;
    const maxH = observation && !actualSize ? height * 0.46 : g.height / 2;
    setOffset([
      Math.max(-maxW, Math.min(maxW, x)),
      Math.max(-maxH, Math.min(maxH, y)),
    ]);
  };

  const end = (event) => {
    if (drag.current?.pointerId !== event.pointerId) return;
    const wasClick = event.type === 'pointerup' && !drag.current.moved && onStageClick && !actualSize;
    const clickPoint = drag.current.start;
    drag.current = null;
    delete event.currentTarget.dataset.dragging;
    if (wasClick) {
      onStageClick(clickPoint.x, clickPoint.y);
    }
  };

  const cx = crosshairPos[0];
  const cy = crosshairPos[1];
  const relX = offset[0] - cx;
  const relY = offset[1] - cy;
  const inView =
    Math.abs(offset[0] - center[0]) <= width / 2 &&
    Math.abs(offset[1] - center[1]) <= height / 2;
  const crosshairInView =
    Math.abs(cx - center[0]) <= width / 2 &&
    Math.abs(cy - center[1]) <= height / 2;
  const outsideCapture =
    g && (Math.abs(relX) > g.width / 2 || Math.abs(relY) > g.height / 2);

  // Corner bracket length for capture window
  const bracket = g ? Math.min(26, g.width * 0.08, g.height * 0.08) : 20;
  const trailPath =
    trail && trail.length > 1
      ? "M" + trail.map(([x, y]) => `${x.toFixed(1)} ${y.toFixed(1)}`).join("L")
      : "";

  // Camera response vector anchored at the crosshair.
  const vecMag = responseVector ? Math.hypot(responseVector[0], responseVector[1]) : 0;
  const vecScale = g ? Math.min(g.radius * 0.85, 130) : 90;
  const vecEndX = cx + (responseVector ? responseVector[0] * vecScale : 0);
  const vecEndY = cy - (responseVector ? responseVector[1] * vecScale : 0);

  return (
    <div
      className={
        actualSize
          ? "observation-surface actual-size-surface"
          : observation
            ? "observation-surface"
            : "preview-surface"
      }
      style={
        actualSize
          ? { "--plot-ratio": width / height, aspectRatio: width / height, width: actualWidth }
          : undefined
      }
    >
      <svg
        viewBox={`${center[0] - width / 2} ${center[1] - height / 2} ${width} ${height}`}
        preserveAspectRatio="xMidYMid meet"
        role={interactive ? "group" : "img"}
        aria-label={
          interactive
            ? "抓取范围，可拖动人物或用方向键微调"
            : "准星、目标与抓取范围示意"
        }
        tabIndex={interactive ? 0 : undefined}
        onPointerDown={(event) => {
          if (!interactive || event.button !== 0 || drag.current) return;
          if (
            actualSize &&
            !event.target.closest("[data-target-position], [data-target], [data-target-hit]")
          ) {
            return;
          }
          const start = localPoint(event);
          const onTarget = !!event.target.closest(
            "[data-target-position], [data-target], [data-target-hit]",
          );
          drag.current = {
            pointerId: event.pointerId,
            start,
            offset: [...offset],
            matrix: event.currentTarget.getScreenCTM().inverse(),
            onTarget,
            moved: false,
          };
          event.currentTarget.dataset.dragging = "true";
          event.currentTarget.setPointerCapture(event.pointerId);
        }}
        onPointerMove={(event) => {
          const current = drag.current;
          if (!interactive || !current || event.pointerId !== current.pointerId) return;
          const point = new DOMPoint(event.clientX, event.clientY).matrixTransform(current.matrix);
          const dx = point.x - current.start.x;
          const dy = point.y - current.start.y;
          if (Math.hypot(dx, dy) > 3) current.moved = true;
          if (current.onTarget || !onStageClick) {
            move(current.offset[0] + dx, current.offset[1] + dy);
          } else if (current.moved) {
            move(point.x, point.y);
          }
        }}
        onPointerUp={end}
        onPointerCancel={end}
        onLostPointerCapture={end}
        onKeyDown={(event) => {
          if (!interactive) return;
          const delta = {
            ArrowLeft: [-1, 0],
            ArrowRight: [1, 0],
            ArrowUp: [0, -1],
            ArrowDown: [0, 1],
          }[event.key];
          if (!delta) return;
          event.preventDefault();
          const step = event.shiftKey ? 10 : 1;
          move(offset[0] + delta[0] * step, offset[1] + delta[1] * step);
        }}
      >
        <defs>
          <pattern id={pattern} width="32" height="32" patternUnits="userSpaceOnUse">
            <circle cx="1" cy="1" r="1" fill="rgba(255,255,255,0.09)" />
          </pattern>
        </defs>

        {/* Tactical dot grid */}
        <rect
          x={center[0] - width / 2}
          y={center[1] - height / 2}
          width={width}
          height={height}
          fill={`url(#${pattern})`}
        />

        {/* Subtle simulated game horizon & center axes */}
        {observation && !actualSize && (
          <g stroke="rgba(255,255,255,0.05)" strokeWidth="1" vectorEffect="non-scaling-stroke">
            <line x1={center[0] - width / 2} y1="0" x2={center[0] + width / 2} y2="0" />
            <line x1="0" y1={center[1] - height / 2} x2="0" y2={center[1] + height / 2} />
          </g>
        )}

        {g && (
          <>
            {/* Crosshair-anchored Capture Window + Detection Rings */}
            <g transform={`translate(${cx},${cy})`}>
              {observation && !actualSize && (
                <g className="capture-window-group">
                  {/* Soft darkened veil inside capture box */}
                  <rect
                    className="observation-capture-frame"
                    x={-g.width / 2}
                    y={-g.height / 2}
                    width={g.width}
                    height={g.height}
                    fill="rgba(122, 167, 255, 0.025)"
                    stroke="rgba(255, 255, 255, 0.34)"
                    strokeDasharray="6 6"
                    strokeWidth="1"
                    vectorEffect="non-scaling-stroke"
                  />
                  {/* Crisp L-corner brackets */}
                  <path
                    d={[
                      `M${-g.width / 2} ${-g.height / 2 + bracket}V${-g.height / 2}H${-g.width / 2 + bracket}`,
                      `M${g.width / 2 - bracket} ${-g.height / 2}H${g.width / 2}V${-g.height / 2 + bracket}`,
                      `M${-g.width / 2} ${g.height / 2 - bracket}V${g.height / 2}H${-g.width / 2 + bracket}`,
                      `M${g.width / 2 - bracket} ${g.height / 2}H${g.width / 2}V${g.height / 2 - bracket}`,
                    ].join(" ")}
                    fill="none"
                    stroke="rgba(255, 255, 255, 0.72)"
                    strokeWidth="2"
                    vectorEffect="non-scaling-stroke"
                  />
                  <text
                    x={-g.width / 2 + 8}
                    y={-g.height / 2 - 8}
                    fill="rgba(255, 255, 255, 0.58)"
                    fontSize={Math.max(11, width / 90)}
                    style={{ fontVariantNumeric: "tabular-nums" }}
                  >
                    采集窗口 {g.width}×{g.height}
                    {modelWidth && modelHeight ? ` · 模型 ${modelWidth}×${modelHeight}` : ""}
                  </text>
                </g>
              )}

              {/* ADS Pickup Ring & BodyLock Follow Ring */}
              {[
                ["radius", "acquire", "var(--accent)"],
                ["follow_radius", "follow", "var(--success)"],
              ].map(
                ([key, stage, strokeColor]) =>
                  ((observation && !actualSize) || stage === mode) && (
                    <circle
                      key={key}
                      data-range={stage}
                      r={g[key]}
                      fill={stage === mode ? "rgba(122, 167, 255, 0.035)" : "none"}
                      stroke={stage === mode ? strokeColor : strokeColor}
                      strokeOpacity={stage === mode ? 0.92 : 0.45}
                      strokeWidth={stage === mode ? 1.75 : 1}
                      vectorEffect="non-scaling-stroke"
                      strokeDasharray={stage === "acquire" ? "7 6" : "3 5"}
                    />
                  ),
              )}

              {/* Arrival / Settling Radius */}
              {observation && !actualSize && arrivalRadius > 1 && (
                <circle
                  r={arrivalRadius}
                  fill="none"
                  stroke="var(--warning)"
                  strokeOpacity="0.45"
                  strokeWidth="1"
                  strokeDasharray="2 3"
                  vectorEffect="non-scaling-stroke"
                />
              )}
            </g>

            {/* Target Silhouette */}
            <g data-target-position="true" transform={`translate(${offset[0]},${offset[1]})`}>
              <TargetSilhouette
                geometry={g}
                points={points}
                setPoints={setPoints}
                disabled={disabled}
                stopMotion={() => setOffset(offset)}
              />
            </g>

            {/* Line from Crosshair to Target Aim Point */}
            <path
              d={`M${cx} ${cy}L${offset[0]} ${offset[1]}`}
              stroke="rgba(255, 255, 255, 0.25)"
              strokeDasharray="4 6"
              vectorEffect="non-scaling-stroke"
            />

            {/* Crosshair Motion Trail */}
            {trailPath && (
              <path
                d={trailPath}
                fill="none"
                stroke="var(--success)"
                strokeOpacity="0.55"
                strokeWidth="2"
                strokeLinecap="round"
                vectorEffect="non-scaling-stroke"
              />
            )}

            {/* Camera response vector */}
            {observation && !actualSize && vecMag > 0.01 && (
              <g>
                <line
                  x1={cx}
                  y1={cy}
                  x2={vecEndX}
                  y2={vecEndY}
                  stroke="var(--success)"
                  strokeWidth="2.2"
                  strokeLinecap="round"
                  vectorEffect="non-scaling-stroke"
                />
                <circle
                  cx={vecEndX}
                  cy={vecEndY}
                  r={Math.min(4.5, width / 160)}
                  fill="var(--success)"
                />
              </g>
            )}

            {/* Target Aim Point Marker */}
            {actualSize && (
              <circle
                data-target-hit="true"
                cx={offset[0]}
                cy={offset[1]}
                r="12"
                fill="transparent"
              />
            )}
            <circle
              data-target="true"
              cx={offset[0]}
              cy={offset[1]}
              r={Math.min(5.5, width / 75)}
              fill="var(--accent)"
              stroke="#0b0f16"
              strokeWidth="1.5"
              vectorEffect="non-scaling-stroke"
            />

            {/* Crosshair Reticle */}
            <g transform={`translate(${cx},${cy})`} data-crosshair="true">
              <circle
                r={Math.min(11, width / 60)}
                fill="none"
                stroke="rgba(255, 255, 255, 0.35)"
                strokeWidth="1"
                vectorEffect="non-scaling-stroke"
              />
              <path
                d="M-13 0H-4M4 0H13M0-13V-4M0 4V13"
                stroke="var(--ink)"
                strokeWidth="1.75"
                strokeLinecap="round"
                vectorEffect="non-scaling-stroke"
              />
              <circle r="1.5" fill="var(--success)" />
            </g>
          </>
        )}
      </svg>

      {observation && g && inView && (
        <span
          className="preview-target-label"
          style={{
            left: `clamp(8px, calc(${50 + ((offset[0] - center[0]) / width) * 100}% + 10px), calc(100% - 48px))`,
            top: `clamp(56px, calc(${50 + ((offset[1] - center[1]) / height) * 100}% - 22px), calc(100% - 76px))`,
          }}
        >
          瞄点
        </span>
      )}
      {observation && outsideCapture ? (
        <span className="observation-outside">目标超出采集窗口</span>
      ) : (
        detail &&
        !crosshairInView && (
          <span className="observation-outside">局部放大 · 准星在画面外</span>
        )
      )}
    </div>
  );
}
