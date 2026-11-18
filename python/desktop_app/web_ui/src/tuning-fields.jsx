import React from "react";
import { ChevronRight } from "lucide-react";
import { Field } from "./fields";

// Keep visual order independent of the configuration schema's storage order.
const panels = {
  acquire: [
    { title: "输出上限", namespace: "gamepad.ads", keys: ["output_limit_x", "output_limit_y"] },
    { title: "响应与抓取", namespace: "gamepad.ads", keys: ["response_time_ms", "pickup_base_radius_px"],
      extra: { title: "L2 触发阈值", keys: ["activation_trigger", "scope_ready_trigger"] } },
  ],
  follow: [
    { title: "输出上限", namespace: "gamepad.bodylock", keys: ["output_limit_x", "output_limit_y"] },
    { title: "响应与跟随", namespace: "gamepad.bodylock",
      keys: ["response_time_x_ms", "response_time_y_ms", "activation_range_px"] },
  ],
  assist: [
    { title: "辅助响应", namespace: "gamepad.assist", keys: ["hipfire_ratio", "input_deadzone"],
      extra: { title: "低速与收尾", keys: ["minimum_position_stick", "arrival_radius_px"] } },
    { title: "手动介入", namespace: "gamepad.ai_aim", keys: ["manual_intent_begin", "manual_intent_full"] },
  ],
  target: [
    { title: "瞄点位置", namespace: "runtime.vision",
      keys: ["target_height_ratio", "target_wide_low_height_ratio", "cue_pickup_offset_y_px"] },
    { title: "敌我识别", namespace: "runtime.vision",
      keys: ["enemy_cue_enabled", "enemy_marker_color", "friendly_filter_enabled", "friendly_marker_color"] },
    { title: "标记与提醒",
      keys: ["gamepad.enemy_mark.enabled", "gamepad.detection_haptics.enabled", "gamepad.detection_haptics.strength"] },
  ],
  fire: [
    { title: "开火", namespace: "gamepad.auto_fire", keys: ["manual_fire_input", "fire_output", "ads_press_delay_ms"],
      extra: { title: "连发时序", keys: ["pulse_period_ms", "pulse_width_ms"] } },
    { title: "压枪", namespace: "gamepad.recoil", keys: ["enabled", "output_amount", "hipfire_multiplier"] },
  ],
};

export function TuningFields({ tab, fields, values, setValue }) {
  const content = panels[tab];
  if (!content) return null;
  const byPath = new Map(fields.map((field) => [field.path, field]));

  const renderFields = (keys, namespace) => keys.map((key) => {
    const path = namespace ? namespace + "." + key : key;
    const field = byPath.get(path);
    if (!field) return null;
    return <Field key={path} field={field} value={values[path]} onChange={(value) => setValue(path, value)} />;
  });

  return (
    <div className={"tuning-form" + (tab === "assist" || tab === "fire" ? " paired" : "")}>
      {content.map(({ title, namespace, keys, extra }) => (
        <section className="tuning-panel" aria-label={title} key={title}>
          <h2>{title}</h2>
          <div className="tuning-rows">{renderFields(keys, namespace)}</div>
          {extra && (
            <details className="disclosure tuning-disclosure">
              <summary>{extra.title}<ChevronRight className="disclosure-chevron" size={16} /></summary>
              <div className="tuning-rows">{renderFields(extra.keys, namespace)}</div>
            </details>
          )}
        </section>
      ))}
    </div>
  );
}
