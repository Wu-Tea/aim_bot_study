import React, { lazy, memo, Suspense } from "react";
import { ChevronRight } from "lucide-react";
import { Field } from "./fields";
import { material } from "./materials";
const SequenceEditor = lazy(() => import("./sequence-editor"));

const paths = (prefix, ...keys) => keys.map((key) => prefix + "." + key);
const vision = (...keys) => paths("runtime.vision", ...keys);
const ads = (...keys) => paths("gamepad.ads", ...keys);
const track = (...keys) => paths("gamepad.bodylock", ...keys);
const assist = (...keys) => paths("gamepad.assist", ...keys);
const fire = (...keys) => paths("gamepad.auto_fire", ...keys);
const visionTargets = {
  title: "目标与瞄点",
  fields: vision("friendly_filter_enabled", "target_height_ratio",
    "target_wide_low_height_ratio", "cue_pickup_offset_y_px"),
};

// The same ownership definition drives rendering and validation navigation.
const sections = {
  perception: {
    title: "画面感知",
    panels: [
      { title: "画面采集", fields: vision("capture_width", "capture_height", "capture_fps", "idle_capture_fps") },
      { title: "敌我标记颜色", fields: vision("enemy_cue_enabled", "enemy_marker_color", "friendly_marker_color") },
    ],
  },
  target: {
    title: "目标规则",
    panels: [
      {
        title: "抓取范围",
        fields: [...ads("pickup_base_radius_px"), ...track("activation_range_px")],
        extra: { title: "L2 触发阈值", fields: ads("activation_trigger", "scope_ready_trigger") },
      },
      visionTargets,
    ],
  },
  control: {
    title: "控制响应",
    panels: [
      {
        title: "定位抓取",
        fields: ads("output_limit_x", "output_limit_y", "minimum_position_stick", "arrival_radius_px", "response_time_ms"),
      },
      {
        title: "跟枪抓取",
        fields: track(
          "output_limit_x",
          "output_limit_y",
          "minimum_position_stick",
          "arrival_radius_px",
          "response_time_x_ms",
          "response_time_y_ms",
        ),
      },
      { title: "手动摇杆优先级", fields: paths("gamepad.ai_aim", "manual_intent_begin", "manual_intent_full") },
      { title: "辅助响应", fields: assist("hipfire_ratio", "input_deadzone") },
      { title: "压枪补偿", fields: paths("gamepad.recoil", "enabled", "output_amount", "hipfire_multiplier") },
    ],
  },
  actions: {
    title: "动作联动",
    panels: [
      {
        title: "开火联动",
        fields: fire("manual_fire_input", "fire_output", "ads_press_delay_ms"),
        extra: { title: "连发时序", fields: fire("pulse_period_ms", "pulse_width_ms") },
      },
      {
        title: "标记与提醒",
        fields: ["gamepad.enemy_mark.enabled", ...paths("gamepad.detection_haptics", "enabled", "strength")],
      },
      { title: "触摸板按键序列", column: "right", fields: paths("gamepad.touch_sequence", "upper", "lower") },
    ],
  },
};

export const behaviorTabs = Object.entries(sections).map(([id, section]) => [id, section.title]);

const sectionByPath = new Map(
  Object.entries(sections).flatMap(([id, section]) =>
    section.panels.flatMap(({ fields, extra }) =>
      [...fields, ...(extra?.fields ?? [])].map((path) => [path, id]),
    ),
  ),
);

export function behaviorSectionFor(path) {
  return sectionByPath.get(path);
}

export const BehaviorFields = memo(function BehaviorFields({ tab, fields, values, setValue, includeVisionTargets = false }) {
  const byPath = new Map(fields.map((field) => [field.path, field]));
  const renderFields = (keys) =>
    keys.map((path) => {
      const field = byPath.get(path);
      if (field?.sequence_keys) {
        return (
          <Suspense key={path} fallback={null}>
            <SequenceEditor
              field={field}
              value={values[path]}
              defaultGap={values["gamepad.touch_sequence.gap_ms"]}
              repeat={values[path + "_repeat"]}
              onRepeat={(checked) => setValue(path + "_repeat", checked)}
              onChange={(value) => setValue(path, value)}
            />
          </Suspense>
        );
      }
      return (
        field && (
          <Field
            key={path}
            field={field}
            value={values[path]}
            onChange={(value) => setValue(path, value)}
          />
        )
      );
    });

  const panels = includeVisionTargets
    ? [...sections.perception.panels, visionTargets]
    : sections[tab].panels;
  const renderPanel = ({ title, fields: keys, extra }) => (
    <section className="tuning-panel" {...material("card")} aria-label={title} key={title}>
      <div className="tuning-panel-header">
        <h2>{title}</h2>
      </div>
      <div className="tuning-rows">{renderFields(keys)}</div>
      {extra && (
        <details className="disclosure tuning-disclosure">
          <summary>
            {extra.title}
            <ChevronRight className="disclosure-chevron" size={16} />
          </summary>
          <div className="tuning-rows">{renderFields(extra.fields)}</div>
        </details>
      )}
    </section>
  );

  if (tab === "actions") {
    return (
      <div className="action-settings">
        <div className="tuning-form">
          {panels.filter((panel) => !panel.column).map(renderPanel)}
        </div>
        <div className="tuning-form">
          {panels.filter((panel) => panel.column === "right").map(renderPanel)}
        </div>
      </div>
    );
  }
  return (
    <div
      className={[
        "tuning-form",
        tab !== "target" && "paired",
        tab === "control" && "control-tuning",
      ]
        .filter(Boolean)
        .join(" ")}
    >
      {panels.map(renderPanel)}
    </div>
  );
});
