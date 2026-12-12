import { Menu, Select } from "./controls";
import React, { memo, useEffect, useState } from "react";
import { ArrowLeft } from "lucide-react";
import { rpc, copy } from "./bridge";
import { CurveSettings } from "./curve-settings";
import { CurveEditor } from "./curve-editor";
import { useCurveNavigation } from "./curve-navigation";
import { material } from "./materials";
import { FieldHelp, fieldNumber } from './field-help';
import { evaluateCurve, displayPoints, curveLabel, curvePath } from "./curve-preview";

const identity = { schema_version: 1, kind: 'normalized_stick_response', name: '新曲线',
  interpolation: 'piecewise_linear', points: [[0, 0], [1, 1]], source: { kind: 'manual' } };

const CurveThumbnail = memo(function CurveThumbnail({curve}) {
  return <svg className="curve-thumbnail" aria-hidden="true" viewBox="0 0 660 410">
    <path data-curve-line="" d={curvePath(displayPoints(curve))} fill="none" stroke="currentColor"
      strokeWidth="2" vectorEffect="non-scaling-stroke"/>
  </svg>;
});

export function CurveWorkspace({ view, draft, seeds, fields, setValue, onApply, run, cache, onStateChange, saveRef, active }) {
  const [library, setLibrary] = useState({ entries: [], errors: [] });
  const [baseId, setBaseId] = useState(cache.baseId || ''), [targetId, setTargetId] = useState(cache.targetId || '');
  const [preparing, setPreparing] = useState(cache.preparing || false);
  const [result, setResult] = useState(cache.result || null), [probe, setProbe] = useState(cache.probe ?? 50);
  const [edit, setEdit] = useState(cache.edit || null), [original, setOriginal] = useState(cache.original || null);
  const [editorOpen, setEditorOpen] = useState(cache.editorOpen ?? !!cache.edit);
  const [pointEdit, setPointEdit] = useState(cache.pointEdit || null), [archiveConfirm, setArchiveConfirm] = useState(false);
  const [selectedPoint, setSelectedPoint] = useState(cache.pointEdit?.index ?? cache.selectedPoint ?? 1);
  const [imported, setImported] = useState(cache.imported || []);
  const [message, setMessage] = useState('');
  const [discard, setDiscard] = useState(null);
  const [ready, setReady] = useState(false);
  const [loadError, setLoadError] = useState(''), [loadAttempt, setLoadAttempt] = useState(0);
  const entries = [...imported, ...library.entries];
  const base = entries.find((e) => e.id === baseId), target = entries.find((e) => e.id === targetId);
  const dirty = edit && JSON.stringify(edit) !== JSON.stringify(original);
  const editPending = !!edit && (!!dirty || !!pointEdit || !edit.id || !!edit.temporary);
  const validWindow = (curve) => ['deadzone','compensation'].every((key) => {
    const start=curve?.[key]?.start ?? 0, end=curve?.[key]?.end ?? 0;
    return Number.isFinite(start) && Number.isFinite(end) && start >= 0 && end >= 0 && start+end < 1;
  });
  const editValid = !edit || validWindow(edit);
  const screen = view !== 'library' ? 'settings' : preparing ? 'composition' : edit && editorOpen ? 'editor' : 'list';
  const navigation = useCurveNavigation(screen, cache);
  const compositionPending = !!(baseId || targetId || result);
  const changeSelection = (setter, value) => { setter(value); setResult(null); setMessage(''); };
  useEffect(() => { Object.assign(cache, { edit, original, pointEdit, selectedPoint, editorOpen }); }, [cache, edit, original, pointEdit, selectedPoint, editorOpen]);
  useEffect(() => { Object.assign(cache, { baseId, targetId, preparing, result, probe, imported }); }, [cache, baseId, targetId, preparing, result, probe, imported]);
  useEffect(() => { onStateChange(editPending || compositionPending); }, [editPending, compositionPending, onStateChange]);
  useEffect(() => {
    let active = true;
    setReady(false); setLoadError('');
    (async () => {
      const data = await rpc('curve_library');
      if (active) { setLibrary(data); setReady(true); }

    })().catch((error) => { if (active) setLoadError(error.message); });
    return () => { active = false; };
  }, [loadAttempt]);
  const calculate = () => run('正在计算…', async () => {
    const computed = await rpc('curve_compose', { base, target, name: `${curveLabel(base)} → ${curveLabel(target)}`.slice(0, 80) });
    setResult(computed); setMessage('');
  });
  const openEditor = (entry, button) => {
    navigation.enter(button, entry.id);
    setEdit(copy(entry)); setOriginal(copy(entry)); setPointEdit(null); setSelectedPoint(1);
    setArchiveConfirm(false); setMessage(''); setEditorOpen(true);
  };
  const resumeEditor = button => { navigation.enter(button, edit.id); setEditorOpen(true); };
  const backToLibrary = () => {
    navigation.leave(edit.id);
    setEditorOpen(false); setArchiveConfirm(false);
    // Navigation preserves both applied edits and unfinished point text.
    if (!editPending) { setEdit(null); setOriginal(null); }
  };
  const importCurve = () => run('正在导入…', async () => {
    const data = await rpc('curve_import');
    if (!data) return;
    const entry = { ...data, id: `import-${Date.now()}`, temporary: true };
    setImported((prev) => [...prev, entry]);
    if (!preparing) openEditor(entry, navigation.root.current?.querySelector("[data-import]"));
    else changeSelection(setBaseId, entry.id);
  });
  const saveLibrary = (asNew = false) => run('正在保存曲线…', async () => {
    if (!editValid) { setMessage('起点与终点之和必须小于 100%，请保留有效区间。'); return; }
    const id = !asNew && !edit.readonly && !edit.temporary ? edit.id : undefined;
    const data = await rpc('curve_library_save', { ...edit, id, original: id ? original : undefined });
    const created = !id && data.entries.find(item => !library.entries.some(previous => previous.id === item.id) && item.name === edit.name.trim());
    navigation.leave(id || created?.id || edit.id);
    const recalculate = id && result && (id === baseId || id === targetId);
    if (recalculate) setResult(null);
    setLibrary(data); setEdit(null); setOriginal(null);
    setMessage(recalculate ? '曲线已保存。请重新计算转译曲线。' : '已保存到曲线库');
  });
  const archiveCurve = () => run('正在归档曲线…', async () => {
    const data = await rpc('curve_library_archive', { id: edit.id, original });
    navigation.leave(null);
    setLibrary(data);
    if (baseId === edit.id) changeSelection(setBaseId, '');
    if (targetId === edit.id) changeSelection(setTargetId, '');
    setMessage(`已归档“${edit.name}”`);
    setEdit(null); setOriginal(null); setArchiveConfirm(false);
  });
  const saveResult = () => run('正在保存曲线…', async () => {
    setLibrary(await rpc('curve_library_save', result)); setMessage('转译曲线已保存到曲线库'); setPreparing(false); setResult(null); setBaseId(''); setTargetId('');
  });
  const exportCurve = (curve) => run('正在导出曲线…', async () => {
    const path = await rpc('curve_export', curve);
    return path ? `已导出到 ${path}` : undefined;
  });
  const discardChanges = () => {
    if (discard === 'edit') { if (screen === 'editor') navigation.leave(edit.id); setEdit(null); setOriginal(null); setPointEdit(null); setEditorOpen(false); setArchiveConfirm(false); }
    else { setBaseId(''); setTargetId(''); setResult(null); setProbe(50); setPreparing(false); }
    setDiscard(null); setMessage('已放弃未保存的修改');
  };
  // Ctrl+S belongs to the current workspace; library edits never save a profile.
  useEffect(() => {
    const saveCurrent = view === 'library' ? () => {
      if (edit && !preparing) {
        setEditorOpen(true);
        if (pointEdit) { setMessage('请先应用或取消点位编辑，再保存曲线。'); return; }
        if (!edit.name.trim()) { setMessage('请填写曲线名称。'); return; }
        return saveLibrary();
      }
      if (result) {
        setPreparing(true);
        if (!result.name.trim()) { setMessage('请填写曲线名称。'); return; }
        return saveResult();
      }
      setMessage(compositionPending ? '请先计算转译曲线，再存入曲线库。' : '请先选择或新建一条曲线。');
    } : null;
    saveRef.current = saveCurrent;
    return () => { if (saveRef.current === saveCurrent) saveRef.current = null; };
  });
  const sample = result && base && target && {
    target: evaluateCurve(target, probe / 100),
    output: evaluateCurve(result, probe / 100),
    actual: evaluateCurve(base, evaluateCurve(result, probe / 100)),
  };
  const canSaveCurve = editValid && !pointEdit && !!edit?.name.trim();
  const storedCurve = !!(edit?.id && !edit.readonly && !edit.temporary);
  const editorActions = edit ? [
    ...(storedCurve ? [{ label: '另存副本', disabled: !canSaveCurve, action: () => saveLibrary(true) }] : []),
    { label: '导出曲线…', disabled: !canSaveCurve, action: () => exportCurve(edit) },
    ...(editPending ? [{ label: '放弃修改', danger: true, action: () => setDiscard('edit') }] : []),
    ...(storedCurve ? [{ label: '移入归档', disabled: editPending, action: () => setArchiveConfirm(true) }] : []),
  ] : [];
  return <div className="curve-workspace" ref={navigation.root}>
    {navigation.graphic}
    {view === 'library' && message && <p role="status" className="curve-status">{message}</p>}
    {loadError && <div className="inline-error">{loadError}<button onClick={() => setLoadAttempt((n) => n + 1)}>重新读取曲线库</button></div>}
    {view === 'library' && discard && <div className="curve-library-toolbar" role="alert"><span>放弃这次{discard === 'edit' ? '曲线编辑' : '曲线换算'}？未保存的修改将丢失。</span><button onClick={discardChanges}>确认放弃</button><button onClick={() => setDiscard(null)}>保留修改</button></div>}
    {view === 'transfer' ? <CurveSettings key={draft.id} draft={draft} seeds={seeds} active={active}
      library={library.entries} ready={ready} fields={fields} setValue={setValue}
      onStage={onApply}/> : preparing ? <>
      <div className="curve-library-toolbar"><button onClick={() => setPreparing(false)}><ArrowLeft size={16} />返回曲线库</button><h2>制作转译曲线</h2>{compositionPending && <button onClick={() => setDiscard('composition')}>放弃制作</button>}</div>
      <section className="curve-compose-surface" {...material("card")}><div className="curve-selection">
        <label className="stack">当前游戏响应曲线<Select aria-label="当前游戏响应曲线" value={baseId} onChange={(e) => changeSelection(setBaseId, e.target.value)}>
          <option value="">请选择</option>{entries.map((e) => <option key={e.id} value={e.id}>{curveLabel(e)}{e.temporary ? '（临时导入）' : ''}</option>)}
        </Select></label>
        <label className="stack">目标响应曲线<Select aria-label="目标响应曲线" value={targetId} onChange={(e) => changeSelection(setTargetId, e.target.value)}>
          <option value="">请选择</option>
          {entries.map((e) => <option key={e.id} value={e.id}>{curveLabel(e)}</option>)}
        </Select></label>
        <div className="curve-selection-actions"><button className="primary" disabled={!base || !target || !ready} onClick={calculate}>计算转译曲线</button><button className="quiet" onClick={importCurve}>临时导入…</button></div>
      </div>
      {sample ? <div className="curve-layout curve-result">
        <div className="chart">
          <div className="curve-legend"><span className="curve-key-game">游戏响应</span><span className="curve-key-target">目标响应</span><span className="curve-key-output">转译输出</span></div>
          <div className="chart-title"><span>输出 / 响应 %</span><span>输入 %</span></div>
          <svg viewBox="0 0 660 410" aria-label="游戏响应、目标响应与转译输出" className="curve-composition-plot">
            {[0,.25,.5,.75,1].map((f) => <g key={f}><path d={`M50 ${360-f*310}H610M${50+f*560} 50V360`} stroke="var(--line-muted)"/><text x="6" y={364-f*310}>{f*100}</text><text x={50+f*560} y="390" textAnchor="middle">{f*100}</text></g>)}
            <path id="baseCurve" d={curvePath(displayPoints(base))} fill="none" stroke="var(--muted)" strokeWidth="2" strokeDasharray="6 5"/>
            <path id="targetCurve" d={curvePath(displayPoints(target))} fill="none" stroke="var(--accent)" strokeWidth="3"/>
            <path id="translationCurve" d={curvePath(displayPoints(result))} fill="none" stroke="var(--warning)" strokeWidth="3" strokeDasharray="10 3 2 3"/>
          </svg>
        </div>
        <aside className="curve-side"><h2>换算结果</h2>
          <label className="stack">曲线名称<input aria-label="计算结果名称" maxLength="80" value={result.name} onChange={(e) => setResult({ ...result, name: e.target.value })}/></label>
          <div className="curve-probe-control"><label htmlFor="composition-probe">验证输入 <output>{probe}%</output></label><input id="composition-probe" type="range" min="0" max="100" value={probe} onChange={(e) => setProbe(Number(e.target.value))}/></div>
          <dl className="curve-readout"><div><dt>转译输出</dt><dd>{(sample.output*100).toFixed(2)}%</dd></div><div><dt>目标响应</dt><dd>{(sample.target*100).toFixed(2)}%</dd></div><div><dt>计算响应</dt><dd>{(sample.actual*100).toFixed(2)}%</dd></div><div><dt>偏差 / 百分点</dt><dd>{(Math.abs(sample.actual-sample.target)*100).toFixed(3)}</dd></div></dl>
          <div className="curve-result-actions"><button className="primary" title="存入曲线库（Ctrl+S）" disabled={!result.name.trim()} onClick={saveResult}>存入曲线库</button><button className="quiet" disabled={!result.name.trim()} onClick={() => exportCurve(result)}>导出…</button></div>
        </aside>
      </div> : null}</section>
    </> : <>
      {(!edit || !editorOpen) && <>
      {edit && <div className="curve-library-toolbar"><button data-resume="" onClick={e => resumeEditor(e.currentTarget)}>
        <CurveThumbnail curve={editValid ? edit : original}/>继续编辑</button><span>{edit.name} · 未保存</span><button onClick={() => setDiscard('edit')}>放弃修改</button></div>}
      <div className="curve-library-toolbar"><button data-new="" className="primary" disabled={editPending} onClick={e => openEditor(identity,e.currentTarget)}>新建曲线</button><button className="quiet" disabled={editPending} onClick={() => { setPreparing(true); setMessage(''); }}>{baseId || targetId ? '继续制作转译曲线' : '制作转译曲线'}</button><button data-import="" className="quiet" disabled={editPending} onClick={importCurve}>导入曲线…</button></div>
      {library.errors.map((e) => <p className="inline-error" key={e}>{e}</p>)}
      <div className="tablewrap" {...material("card")}><table className="profiletable"><thead><tr><th>曲线名称</th><th>来源</th><th>起点 / 终点死区</th></tr></thead><tbody>
        {library.entries.map((e) => <tr key={e.id}>
          <td><button className="quiet table-name curve-entry" data-curve-id={e.id} disabled={editPending && edit.id !== e.id}
            onClick={event => edit?.id === e.id ? resumeEditor(event.currentTarget) : openEditor(e,event.currentTarget)}>
            <CurveThumbnail curve={edit?.id === e.id && editValid ? edit : e}/>
            {e.name}</button></td>
          <td>{e.readonly ? '内置 · ' : ''}{{measurement:'实测',analytic:'公式',calculated:'曲线换算',manual:'手动编辑'}[e.source?.kind] || '导入'}</td>
          <td>{Number(((e.deadzone?.start ?? 0)*100).toFixed(2))}% / {Number(((e.deadzone?.end ?? 0)*100).toFixed(2))}%</td>
        </tr>)}
      </tbody></table></div>
      </>}
      {edit && editorOpen && <section className="curve-library-editor" {...material("card")}>
        <div className="curve-library-toolbar"><button data-editor-back="" className="quiet" onClick={backToLibrary}><ArrowLeft size={16} />返回曲线库</button><label>名称<input className="text-field" aria-label="库中曲线名称" maxLength="80" value={edit.name} onChange={(e) => setEdit({ ...edit, name: e.target.value })}/></label>
          {editPending && <span className="dirty">未保存</span>}
          <button className="primary" title="保存曲线（Ctrl+S）" disabled={!canSaveCurve} onClick={() => saveLibrary(false)}>{edit.readonly ? '保存为副本' : '保存曲线'}</button>
          <Menu label="曲线操作" items={editorActions} />
        </div>
        {archiveConfirm && <div className="curve-library-toolbar"><span>归档“{edit.name}”？使用它的配置会保留已保存的曲线。</span><button disabled={editPending} onClick={archiveCurve}>确认归档</button><button onClick={() => setArchiveConfirm(false)}>取消</button></div>}
        {edit.source?.url && /^https?:\/\//.test(edit.source.url) && <a href={edit.source.url} target="_blank" rel="noreferrer">数据来源</a>}
        {edit.source?.kind === 'calculated' && <p className="curve-status">{edit.source.base_name} → {edit.source.target_name}</p>}
        <div className="curve-edit-grid">
        {editValid && <CurveEditor key={edit.id || 'new'} draft={{ curve: { algorithm:'custom_lut', definition: edit } }}
          onCurve={(curve) => setEdit({ ...edit, points: curve.definition.points, source: { ...edit.source, kind:'manual' } })}
          pointEdit={pointEdit} onPointEdit={setPointEdit} selected={selectedPoint} setSelected={setSelectedPoint}/>}
        <section className="curve-deadzones" aria-label="曲线死区">
          {['start','end'].map((key,i) => <div className="stack" key={key}>
            <div className="field-label"><label htmlFor={'curve-deadzone-'+key}>{i ? '终点死区' : '起点死区'}</label><FieldHelp field={{label:i?'终点死区':'起点死区',scale:100,unit:'%',help:i?'这条曲线在输入接近满幅的最后 $value 区间直接达到最大响应。调大会更早达到满响应。':'这条曲线忽略起点 $value 以内的输入。调大会忽略更多小幅输入；0% 不留起点死区。'}} value={edit.deadzone?.[key] ?? 0}/></div><span className="number"><input id={'curve-deadzone-'+key} type="number" min="0" max="100" step="any" aria-label={i ? '终点死区' : '起点死区'}
              aria-invalid={!editValid} value={Number.isFinite(edit.deadzone?.[key] ?? 0) ? fieldNumber({scale:100},edit.deadzone?.[key] ?? 0) : ''}
              onChange={(e) => setEdit({...edit, schema_version:2, deadzone:{...edit.deadzone,[key]:e.target.value === '' ? NaN : Number(e.target.value)/100}})}/><span>%</span></span>
          </div>)}
        </section>
        {!editValid && <p role="alert" className="inline-error">起点与终点之和必须小于 100%，请保留有效区间。</p>}
        {edit.compensation && <p className="curve-status">补偿输出范围 {(100*edit.compensation.start).toFixed(2)}%～{(100*(1-edit.compensation.end)).toFixed(2)}%</p>}
        </div>
      </section>}
    </>}
  </div>;
}
