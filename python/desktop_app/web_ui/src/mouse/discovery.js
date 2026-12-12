import { useLayoutEffect, useRef, useState } from "react";
import { rpc } from "../bridge";

export const mouseName = (d) => d?.label || d?.name || "未知鼠标";
export const usable = (d) => Number.isInteger(d?.id) && !d.unavailable;

export function useMouseDevices(enabled) {
  const [attempt, retry] = useState(0);
  const [state, update] = useState({ devices: [], loading: true });
  const selected = useRef(null);
  useLayoutEffect(() => {
    if (!enabled) return;
    let current = true;
    update({ devices: [], loading: true });
    rpc("mouse_devices").then((devices) => {
      if (!current) return;
      const ready = devices.filter(usable);
      const chosen = devices.filter((d) => d.name === selected.current);
      const device = chosen.length === 1 ? chosen[0] :
        selected.current ? null : ready.length === 1 ? ready[0] : devices.length === 1 ? devices[0] : null;
      const missing = !!selected.current && !device;
      if (device) selected.current = device.name;
      update({ devices, device, missing });
    }).catch((error) => {
      if (current) update({ devices: [], error: error.message });
    });
    return () => { current = false; };
  }, [enabled, attempt]);
  return { ...state, ready: enabled && usable(state.device),
    refresh: () => retry((n) => n + 1),
    choose: (device) => {
      selected.current = device?.name || null;
      update({ devices: state.devices, device });
    },
  };
}
