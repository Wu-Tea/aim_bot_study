import React, { useEffect, useState } from "react";
import { rpc, eq } from "../bridge";
import { Select } from "../controls";
import { fieldDisplayValue } from "../field-help";
import "../styles/history.css";

function flatten(data, prefix = "", out = {}) {
  for (const [key, value] of Object.entries(data)) {
    const path = prefix + key;
    if (value && typeof value === "object" && !Array.isArray(value))
      flatten(value, path + ".", out);
    else out[path] = value;
  }
  return out;
}

function differences(current, other, fields) {
  const rows = [];
  const left = { ...flatten(current.config), ...current.values };
  const right = { ...flatten(other.config), ...other.values };
  const names = new Map(fields.map((f) => [f.path, f]));
  const labels = {
    "runtime.game": "运行配置标识",
    "curve.algorithm": "响应曲线算法",
    "curve.definition.name": "响应曲线名称",
    "curve.definition.points": "响应曲线控制点",
    "curve.definition.deadzone.start": "曲线起点死区",
    "curve.definition.deadzone.end": "曲线终点死区",
    "curve.definition.compensation.start": "曲线起点补偿",
    "curve.definition.compensation.end": "曲线终点补偿",
  };
  flatten(current.curve, "curve.", left);
  flatten(other.curve, "curve.", right);
  const algorithms = { linear: "线性 1:1", custom_lut: "自定义曲线", cod_dynamic_legacy_lut: "COD 动态", cod_linear_legacy_lut: "COD 线性" };
  for (const key of new Set([...Object.keys(left), ...Object.keys(right)])) {
    if (eq(left[key], right[key])) continue;
    const field = names.get(key);
    const render = (value) => {
      if (value === undefined) return "未设置";
      if (key === "curve.algorithm") return algorithms[value] ?? value;
      if (key === "gamepad.output_transfer.custom_points" && value)
        value = value.split(";").map((pair) => pair.split(":"));
      if (Array.isArray(value)) return <details>
        <summary>{value.length} 个控制点</summary>
        {value.map((pair, i) => <div key={i}>{Array.isArray(pair) ? pair.join(" → ") : String(pair)}</div>)}
      </details>;
      if (field) return fieldDisplayValue(field, value);
      if (typeof value === "boolean") return value ? "开启" : "关闭";
      return String(value);
    };
    const a = render(left[key]), b = render(right[key]);
    rows.push({
      key, label: field ? field.label : labels[key] ?? key,
      left: a === b ? String(left[key]) : a, right: a === b ? String(right[key]) : b,
    });
  }
  return rows;
}

export default function ProfileHistory({ modal, fields, onClose, onRestore, busy }) {
  const { current, saved, peers } = modal;
  const { id, revision } = current;
  const [catalog, setCatalog] = useState({ entries: [], errors: [] });
  const [page, setPage] = useState({ before: null });
  const [loading, setLoading] = useState(true);
  const [listError, setListError] = useState("");
  const [choice, setChoice] = useState(saved ? "saved" : "");
  const [preview, setPreview] = useState(null);
  const [attempt, setAttempt] = useState(0);

  useEffect(() => {
    let active = true;
    setLoading(true);
    setListError("");
    rpc("profile_history", { id, revision, before: page.before }).then((data) => {
      if (!active) return;
      setCatalog((old) => ({
        entries: [...old.entries, ...data.entries],
        errors: [...old.errors, ...data.errors],
        more: data.more,
      }));
      setChoice((old) => old || data.entries[0]?.stamp || "");
    }).catch((err) => {
      if (active) setListError(err.message);
    }).finally(() => { if (active) setLoading(false); });
    return () => { active = false; };
  }, [id, revision, page]);

  const history = catalog.entries.find((entry) => entry.stamp === choice);
  const stamp = history?.stamp;
  useEffect(() => {
    if (!stamp) return;
    let active = true;
    rpc("history_preview", { id, revision, stamp }).then((data) => {
      if (active) setPreview({ stamp, data });
    }).catch((err) => {
      if (active) setPreview({ stamp, error: err.message });
    });
    return () => { active = false; };
  }, [id, revision, stamp, attempt]);

  const version = preview?.stamp === stamp && preview;
  const peer = peers.find(({ profile }) => profile.id === choice);
  const other = choice === "saved" ? saved : peer?.profile ?? version?.data;
  const rows = other ? differences(current, other, fields) : [];
  const sameName = (p) => [current, ...peers.map((x) => x.profile)].filter((q) => q.name === p.name).length > 1;
  const title = (p) => sameName(p) ? p.name + " · " + p.id.slice(-6) : p.name;
  return (
    <section className="profile-history">
      <p className="copyable">正在对比 <strong>{title(current)}</strong>{saved ? " 的未保存草稿" : " 的已保存内容"}</p>
      <div className="history-select">
        <label>对比对象
          <Select value={choice} onChange={(e) => { setPreview(null); setChoice(e.target.value); }}>
            {!choice && <option value="" disabled>{loading ? "正在读取历史…" : "暂无不同的历史版本"}</option>}
            {saved && <option value="saved">当前配置上次保存的内容</option>}
            {catalog.entries.map(({ stamp, label }) =>
              <option key={stamp} value={stamp}>历史版本 · {label}</option>)}
            {peers.map(({ profile, dirty }) => <option key={profile.id} value={profile.id}>
              {"其他配置 · " + title(profile) + (dirty ? "（未保存）" : "")}
            </option>)}
          </Select>
        </label>
        {catalog.more && !listError && <button type="button" disabled={loading}
          onClick={() => setPage({ before: catalog.entries.at(-1).stamp })}>
          {loading ? "读取中…" : "加载更早版本"}
        </button>}
      </div>
      {listError && <p role="alert">{listError} <button type="button" onClick={() => setPage({ ...page })}>重试读取</button></p>}
      {catalog.errors.length > 0 && <details className="copyable">
        <summary>有 {catalog.errors.length} 份备份无法读取</summary>
        {catalog.errors.map((error) => <p key={error}>{error}</p>)}
      </details>}
      {history && !other && (version?.error ?
        <p role="alert">{version.error} <button type="button" onClick={() => {
          setPreview(null); setAttempt((a) => a + 1);
        }}>重新读取版本</button></p> : <p role="status">正在读取历史版本…</p>)}
      {other && <p role="status">{rows.length ? rows.length + " 项差异" : "参数与曲线一致"}</p>}
      {rows.length > 0 && <div className="history-table copyable" role="region" aria-label="配置差异" tabIndex={0} key={choice}>
        <table>
          <caption className="sr-only">参数和曲线变化</caption>
          <thead><tr>
            <th scope="col">设置</th><th scope="col">{saved ? "当前草稿" : "当前配置"}</th>
            <th scope="col">{history ? "历史版本" : peer ? "其他配置" : "上次保存"}</th>
          </tr></thead>
          <tbody>{rows.map((row) => <tr key={row.key}>
            <th scope="row" title={row.key}>{row.label}</th><td>{row.left}</td><td>{row.right}</td>
          </tr>)}</tbody>
        </table>
      </div>}
      {history && other && rows.length > 0 && <p>
        {saved ? "将替换此配置未保存的草稿。" : ""}仅载入参数和曲线，保存后写入配置。
      </p>}
      <div className="actions">
        <button type="button" onClick={onClose}>关闭</button>
        {history && <button type="button" className="primary" disabled={!other || !rows.length || !!busy}
          onClick={() => onRestore(stamp, other)}>
          {busy || (saved ? "用此版本替换草稿" : "载入历史版本到草稿")}
        </button>}
      </div>
    </section>
  );
}
