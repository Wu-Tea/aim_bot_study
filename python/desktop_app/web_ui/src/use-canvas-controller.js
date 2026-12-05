import { useCallback, useEffect, useRef, useState } from "react";
import { rpc } from "./bridge";

// A session owns the controller clock, its state and any computed-but-unpainted frames.
export function useCanvasController({ draft, sceneKey, visible, running, getScene, getSpeed, getCruiseMode, onFrame, onError }) {
  const current = useRef(null);
  const actions = useRef(null);
  actions.current = { getScene, getSpeed, getCruiseMode, onFrame, onError };
  const [result, setResult] = useState(null);

  const reset = useCallback(() => {
    const session = current.current;
    current.current = null;
    if (session?.id) rpc("canvas_end", { id: session.id }).catch(() => {});
    setResult(null);
  }, []);
  useEffect(() => reset, [draft, sceneKey, visible, reset]);

  useEffect(() => {
    if (!visible || !running) return;
    let active = true, animation;
    let session = current.current;
    const fail = (error) => {
      if (current.current !== session) return;
      reset();
      actions.current.onError(error.message);
    };
    if (!session) {
      session = { id: null, queue: [], loading: false };
      current.current = session;
      rpc("canvas_begin", { draft, scene: actions.current.getScene() }).then(({ id }) => {
        if (current.current !== session) return rpc("canvas_end", { id });
        session.id = id;
      }).catch(fail);
    }
    let due = 0;
    const paint = (now) => {
      if (!active || session !== current.current) return;
      if (session.id && !session.loading && session.queue.length <= 2) {
        session.loading = true;
        rpc("canvas_frames", {
          id: session.id,
          speed: actions.current.getSpeed(),
          cruise: actions.current.getCruiseMode?.() ?? "horizontal",
        })
          .then((frames) => { session.queue.push(...frames); })
          .catch(fail).finally(() => { session.loading = false; });
      }
      if (session.queue.length && now + .5 >= due) {
        const frame = session.queue.shift();
        actions.current.onFrame(frame);
        setResult(frame);
        due = due && now - due < 1000 / 60 ? due + 1000 / 60 : now + 1000 / 60;
      }
      animation = requestAnimationFrame(paint);
    };
    animation = requestAnimationFrame(paint);
    return () => { active = false; cancelAnimationFrame(animation); };
  }, [draft, sceneKey, visible, running, reset]);
  return [result, reset];
}
