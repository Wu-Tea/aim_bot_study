import React from "react";
import { Box, RefreshCw } from "lucide-react";
import { mouseName, usable } from "./mouse/discovery";
import { FieldHelp } from "./field-help";
import { Select } from "./controls";
import { Field, isFieldValid } from "./fields";
import { material } from "./materials";

export const mouseTabs = [
  ["input", "设备与灵敏度"],
  ["response", "定位与跟随"],
  ["logging", "补偿与记录"],
];

const sections = {
  input: [
    ["灵敏度", ["dpi", "cm_per_360", "sensitivity"]],
    ["视野与开镜", ["fov", "ads_fov", "ads_multiplier"]],
    ["移动响应", ["speed", "vertical_ratio"]],
    ["手动介入", ["breakaway", "bodylock_deadzone"]],
  ],
  response: [
    ["定位抓取", ["ads_pickup_radius_px", "ads_arrival_radius_px", "ads_response_time_ms", "ads_output_limit_x", "ads_output_limit_y"]],
    ["跟随输出", ["bodylock_output_limit_x", "bodylock_output_limit_y", "bodylock_response_time_x_ms", "bodylock_response_time_y_ms", "hipfire_ratio"]],
    ["跟随范围", ["bodylock_range_px", "bodylock_point_tolerance_px"]],
    ["速度变化", ["bodylock_accel_ms", "bodylock_decel_ms"]],
  ],
  logging: [
    ["开火补偿", ["recoil_enabled", "recoil_require_ads", "recoil_counts_per_second"]],
    ["运行记录", ["log_enabled", "log_max_mb"]],
  ],
};

export function mouseSectionFor(path) {
  if (path === "mouse.independent_response") return "response";
  return Object.keys(sections).find((id) =>
    sections[id].some(([, keys]) => keys.includes(path.slice(6)))) ?? "input";
}

function Connection({ active, discovery, model, onModel }) {
  const { device, devices, loading, refresh, choose, error, missing } = discovery;
  const running = active?.input_mode === "mouse";
  const anyReady = devices.some(usable);
  const reason = !active && (error || (missing ? "上次选择的鼠标已断开或无法唯一识别，请重新选择。" :
    device?.unavailable || (!anyReady && devices[0]?.unavailable)));
  const placeholder = active ? "手柄正在运行" : loading ? "正在识别鼠标…" : error ? "读取失败" :
    devices.length ? "选择鼠标 · " + devices.length + " 个接口" : "未发现鼠标";
  return <section {...material("card")} className="tuning-panel mouse-connection">
    <div className="mouse-device-row">
      <div className="tuning-panel-header"><h2><label htmlFor="mouse-device">输入鼠标</label></h2>
        <FieldHelp field={{ label: "鼠标校准", help: "运行时对准静止假人，按 Ctrl + Alt + F11 校准腰射，按住右键再按可校准开镜。校准结果在运行反馈中查看，退出或画面高度改变后失效。" }} />
      </div>
      {running ? <strong className="copyable">{mouseName(active.mouse_device)}</strong> :
        <Select id="mouse-device" disabled={!!active || loading || !devices.length}
          aria-describedby="mouse-status" title={device?.name}
          value={active || !device ? "" : String(devices.indexOf(device))}
          onChange={(e) => choose(devices[e.target.value])}>
          <option value="">{placeholder}</option>
          {devices.map((d, i) => <option key={i} value={i} title={d.name}>
            {mouseName(d) + (usable(d) ? "" : " · 仅识别")}
          </option>)}
        </Select>}
      {!running && <button disabled={!!active || loading} onClick={refresh}>
        <RefreshCw className={loading && !active ? "busy-spinner" : ""} size={14}/>刷新鼠标
      </button>}
      <button className="quiet" title={model ? "更换识别模型 · " + model : "选择识别模型"}
        aria-label={model ? "更换识别模型" : "选择识别模型"} onClick={onModel}>
        <Box size={15}/><span>{model || "选择识别模型"}</span>
      </button>
    </div>
    <p id="mouse-status" role={error ? "alert" : "status"} className={"small copyable " + (reason ? "mouse-warning" : "muted")}>
      {running ? "更改参数后请保存，停止并重新启动鼠标后生效。" :
        active ? "请先停止手柄配置，再选择鼠标。" : loading ? "正在读取 Windows 设备和驱动状态…" :
        reason || (device ? "已连接" :
        "请选择输入鼠标。")}
    </p>
  </section>;
}

export function MouseSettings({ fields, values, setValue, active, discovery, model, onModel, section }) {
  const byPath = new Map(fields.map((f) => [f.path, f]));
  const v = (key) => values["mouse." + key];
  const separate = v("independent_response");
  const renderField = (key, locked = false) => {
    const path = "mouse." + key;
    const field = byPath.get(path);
    const invalid = !isFieldValid(field, v(key), values);
    return <Field key={path} field={locked && !invalid ? { ...field, readonly: true } : field}
      value={v(key)} values={values} onChange={(value) => setValue(path, value)} />;
  };
  return <div className="mouse-settings">
    {section === "input" && <Connection {...{ active, discovery, model, onModel }} />}
    {section === "response" && <section className="tuning-panel mouse-stage-mode" {...material("card")}>
      {renderField("independent_response")}
    </section>}
    {sections[section].map(([title, keys], i) => {
      const locked = section === "response" && i < 2 && !separate;
      return <section className="tuning-panel" {...material("card")} key={title}>
        <div className="tuning-panel-header"><h2>{title}</h2>
          {locked && <span className="mouse-estimate muted">独立参数未启用</span>}
        </div>
        {keys.map((key) => renderField(key, locked || (key === "sensitivity" && v("cm_per_360") > 0)))}
      </section>;
    })}
  </div>;
}
