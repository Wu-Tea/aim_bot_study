import React, { useLayoutEffect, useRef } from "react";
import { createPortal } from "react-dom";
import { spatialTransition } from "./scene-motion";

const plotWidth = 660, plotHeight = 410;
function fitPlot(rect) {
  const scale = Math.min(rect.width / plotWidth, rect.height / plotHeight);
  return `translate(${rect.left + (rect.width-plotWidth*scale)/2}px, ${rect.top + (rect.height-plotHeight*scale)/2}px) scale(${scale})`;
}

// Only the curve line travels. The real form and the list swap immediately.
export function useCurveNavigation(screen, cache) {
  const root = useRef(null), overlay = useRef(null);
  const trip = useRef(null), motion = useRef(null);
  const scroller = () => root.current?.closest(".workspace-fields");
  const capture = (element, id) => {
    const rect = element?.getBoundingClientRect();
    const moving = motion.current?.playState === "running";
    trip.current = { from: moving ? getComputedStyle(overlay.current.firstElementChild).transform :
      rect?.width && fitPlot(rect), id };
  };
  const enter = (button, id) => {
    cache.listScroll = scroller()?.scrollTop ?? 0;
    capture(button?.querySelector("svg") ?? button, id);
  };
  const leave = id => capture(root.current?.querySelector(".curve-plot"), id);

  useLayoutEffect(() => {
    const next = trip.current;
    trip.current = null;
    if (!next || !["list", "editor"].includes(screen)) return;
    const list = screen === "list";
    const row = list && next.id ? root.current.querySelector(`[data-curve-id="${CSS.escape(next.id)}"]`) : null;
    const button = list ? row ?? root.current.querySelector("[data-resume], [data-new]") :
      root.current.querySelector("[data-editor-back]");
    const scroll = scroller();
    if (scroll) scroll.scrollTop = list ? cache.listScroll ?? 0 : 0;
    button?.focus({ preventScroll: true });
    if (list) button?.scrollIntoView({ block: "nearest", inline: "nearest" });
    const plot = list ? button?.querySelector("svg") : root.current.querySelector(".curve-plot svg");
    const line = plot?.querySelector("[data-curve-line]");
    const layer = overlay.current;
    if (!line || !scroll || !next.from || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    const bounds = plot.getBoundingClientRect();
    if (!bounds.width || !bounds.height) return;
    const path = layer.firstElementChild;
    path.setAttribute("d", line.getAttribute("d"));
    layer.style.display = "block";
    const clip = scroll.getBoundingClientRect();
    layer.style.clipPath = `inset(${clip.top}px ${innerWidth-clip.right}px ${innerHeight-clip.bottom}px ${clip.left}px)`;
    const animation = path.animate([{ transform: next.from }, { transform: fitPlot(bounds) }], spatialTransition);
    const panel = root.current;
    const startScroll = scroll.scrollTop;
    const onScroll = () => { if (scroll.scrollTop !== startScroll) cancel(); };
    const finish = () => {
      scroll.removeEventListener("scroll", onScroll);
      window.removeEventListener("resize", cancel);
      panel.removeEventListener("input", cancel);
      plot.removeEventListener("pointerdown", cancel);
      layer.style.display = "none";
      line.style.visibility = "";
      motion.current = null;
    };
    line.style.visibility = "hidden";
    motion.current = animation;
    animation.onfinish = finish;
    const cancel = () => { animation.onfinish = null; animation.cancel(); finish(); };
    scroll.addEventListener("scroll", onScroll, { passive: true });
    panel.addEventListener("input", cancel, { once: true });
    window.addEventListener("resize", cancel, { once: true });
    plot.addEventListener("pointerdown", cancel, { once: true });
    return cancel;
  }, [screen, cache]);
  const graphic = createPortal(<svg ref={overlay} className="curve-transition" aria-hidden="true">
    <path fill="none" stroke="currentColor" strokeWidth="2" vectorEffect="non-scaling-stroke"/>
  </svg>, document.body);
  return { root, enter, leave, graphic };
}
