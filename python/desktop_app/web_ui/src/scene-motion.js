// Keep the source recognizable for the first third, then cover most of the distance mid-flight.
export const spatialTransition = { duration: 210, easing: "cubic-bezier(.9,0,.3,1)" };

// Both rectangles are in viewport pixels. A uniform scale preserves the scene aspect ratio.
export function sceneFrames(source, destination) {
  const dx = source.left + source.width / 2 - destination.left - destination.width / 2;
  const dy = source.top + source.height / 2 - destination.top - destination.height / 2;
  const scale = Math.min(source.width / destination.width, source.height / destination.height);
  return [
    { transform: `translate(${dx}px, ${dy}px) scale(${scale})`, opacity: 0.25 },
    { transform: "none", opacity: 1 },
  ];
}

export function expandScene(element, source) {
  if (!element || !source?.width || matchMedia("(prefers-reduced-motion: reduce)").matches) return null;
  const bounds = element.getBoundingClientRect();
  if (!bounds.width || !bounds.height) return null;
  return element.animate(sceneFrames(source, bounds), spatialTransition);
}
