import { Select } from "./controls";
import React, { useState, useEffect, useRef, useMemo, memo } from "react";
import { rpc, fmt } from "./bridge";
import { Dialog } from "radix-ui";
import { Maximize2, X, Play, Pause, RotateCcw } from "lucide-react";
import { RangePlot } from "./range-plot";
import { POSES, POSE_ASSETS, referencePoints } from "./pose-assets";

export const Preview = memo(function Preview({valuesJson,disabled,mode,setMode,showModeSwitch=false,active=true}) {
  const [height,setHeight]=useState(22),[pose,setPose]=useState('standing');
  const [offset,setOffset]=useState([70,0]),[geometry,setGeometry]=useState(null),[error,setError]=useState('');
  const [observing,setObserving]=useState(false),[focus,setFocus]=useState(false);
  const [playing,setPlaying]=useState(false),[speed,setSpeed]=useState(100);
  const [showPoints,setShowPoints]=useState(false),[points,setPoints]=useState(()=>referencePoints('standing'));
  const currentOffset=useRef(offset),request=useRef(0);
  currentOffset.current=offset;
  const requestX=playing?0:offset[0],requestY=offset[1];
  const key=useMemo(()=>JSON.stringify([valuesJson,mode,height,pose,requestX,requestY,playing]),[valuesJson,mode,height,pose,requestX,requestY,playing]);
  useEffect(()=>{
    if(!active)return;
    let alive=true;
    const serial=++request.current;
    const timer=setTimeout(()=>{
      const asset=POSE_ASSETS[pose];
      rpc('geometry',{values:JSON.parse(valuesJson),mode,height,pose,offset:[requestX,requestY],
        body_aspect:asset.crop[2]/asset.crop[3],motion:playing}).then(g=>{
        if(alive && serial===request.current){setGeometry({...g,pose,key});setError('');}
      }).catch(e=>{if(alive && serial===request.current){setGeometry(null);setPlaying(false);setError(e.message);}});
    },serial===1?0:60);
    return ()=>{alive=false;clearTimeout(timer);};
  },[key,active]);
  useEffect(()=>{
    if(!playing || disabled || !active || geometry?.key!==key || !geometry?.samples)return;
    let frame,previous,lastPaint=0,x=currentOffset.current[0];
    const direction=pose==='run_left'?-1:1;
    const tick=now=>{
      if(previous!==undefined)x+=Math.min(now-previous,50)*speed*direction/1000;
      previous=now;
      const w=geometry.width;
      x=((x+w/2)%w+w)%w-w/2;
      if(now-lastPaint>=1000/30){
        lastPaint=now;
        const sample=geometry.samples[Math.round((x/w+.5)*160)];
        setOffset(old=>old[0]===sample.x?old:[sample.x,old[1]]);
      }
      frame=requestAnimationFrame(tick);
    };
    frame=requestAnimationFrame(tick);
    return ()=>cancelAnimationFrame(frame);
  },[playing,disabled,active,geometry,key,speed,pose]);
  useEffect(()=>{
    const hide=()=>{if(document.hidden)setPlaying(false);};
    document.addEventListener('visibilitychange',hide);
    return ()=>document.removeEventListener('visibilitychange',hide);
  },[]);
  useEffect(()=>{if(disabled||!active)setPlaying(false);},[disabled,active]);
  const move=value=>{setPlaying(false);setOffset(value);};
  const changePose=value=>{setPlaying(false);setPose(value);setPoints(referencePoints(value));};
  const observe=value=>{setObserving(value);if(!value)setPlaying(false);};
  const g=geometry,w=g?.width??640,h=g?.height??512,pending=g?.key!==key;
  const radius=g?(mode==='acquire'?g.radius:g.follow_radius):150;
  const sample=g?.samples?.[Math.max(0,Math.min(160,Math.round((offset[0]/w+.5)*160)))];
  const stick=playing?sample?.stick:g?.stick;
  const admitted=g?.admission[mode==='acquire'?'pickup':'tracking'];
  const inside=Math.hypot(...offset)<=radius;
  const state=!g?'正在计算':!admitted?'尺寸不满足条件':!inside?'范围外':mode==='acquire'?'范围内 · 满足尺寸条件':'跟随范围内 · 满足尺寸条件';
  // Overview includes the target and crosshair; detail changes the view only.
  const span=Math.max(radius*2.4,w+(g?.body_width??40),h+(g?.body_height??100))*1.08;
  const detailSpan=Math.max(g?.body_width??40,g?.body_height??100)*1.35;
  const center=focus&&g?[offset[0]-g.aim[0]+g.body_width/2,offset[1]-g.aim[1]+g.body_height/2]:[0,0];
  const controls=expanded=><div className="scenario-controls">
    <div className="scenario-selects">
      <label>姿态<Select aria-label="姿态" value={pose} onChange={e=>changePose(e.target.value)} disabled={disabled}>
        {Object.entries(POSES).map(([id,label])=><option key={id} value={id}>{label}</option>)}
      </Select></label>
      <label>视图<Select aria-label="预览视图" value={focus?'detail':'overview'} onChange={e=>setFocus(e.target.value==='detail')}>
        <option value="overview">范围全景</option><option value="detail">目标细节</option>
      </Select></label>
    </div>
    <div className="scenario-motion">
      <button disabled={disabled||!g||!!error} aria-pressed={playing} onClick={()=>setPlaying(v=>!v)}>
        {playing?<Pause size={16}/>:<Play size={16}/>} {playing?'暂停移动':'播放移动'}
      </button>
      <Select aria-label="目标移动速度" value={speed} onChange={e=>setSpeed(Number(e.target.value))}>
        <option value="50">50 px/s</option><option value="100">100 px/s</option><option value="200">200 px/s</option>
      </Select>
      <button className="icon-button quiet" aria-label="复位目标" title="复位目标" onClick={()=>move([70,0])}><RotateCcw size={16}/></button>
    </div>
    {expanded && <p className="note">移动沿画面横向循环；侧身跑姿朝移动方向。响应使用当前参数的线性示例，不含镜头反馈或真实跟踪。</p>}
  </div>;
  const positions=()=><div className="preview-positions">
    {[[0,'到点'],[.15,'近距'],[.5,'中距'],[1,'边界']].map(([fraction,label])=><button key={label} disabled={disabled||!g}
      onClick={()=>move([radius*fraction,0])}>{label}</button>)}
  </div>;
  const coordinates=()=><div className="preview-coordinates">
    <span>横向 <strong>{fmt(Number(offset[0].toFixed(1)))} px</strong></span>
    <span>纵向 <strong>{fmt(Number(offset[1].toFixed(1)))} px</strong></span>
    <span>距准星 <strong>{fmt(Number(Math.hypot(...offset).toFixed(1)))} px</strong></span>
  </div>;
  const settings=expanded=><details className="preview-settings" open={expanded||undefined}>
    <summary>尺寸与位置</summary>
    <div className="preview-options">
      <label>目标高度 <input type="range" min="1" max="90" value={height}
        onChange={e=>{setPlaying(false);setHeight(Number(e.target.value));}}/><span>{height}%</span></label>
      <label>水平偏差 <input type="number" value={fmt(offset[0])} min={-w/2} max={w/2}
        onChange={e=>{if(e.target.value!=='')move([Number(e.target.value),offset[1]]);}}/> px</label>
      <label>垂直偏差 <input type="number" value={fmt(offset[1])} min={-h/2} max={h/2}
        onChange={e=>{if(e.target.value!=='')move([offset[0],Number(e.target.value)]);}}/> px</label>
    </div>
  </details>;
  const readout=()=><div className="scenario-readout">
    <div className="preview-readout"><span>实际{mode==='acquire'?'抓取':'跟随'}半径</span><strong>{g?radius.toFixed(1):'—'} <small>px</small></strong></div>
    <p className="scenario-state" data-admitted={!!admitted} data-inside={inside}>{pending?'正在更新计算…':state}</p>
    <div className="preview-info"><h3>线性响应示例（非实时）</h3><dl>
      {['横向','纵向'].map((label,i)=><div key={label}><dt>{label}</dt><dd data-response-axis={i}>{pending||stick?.[i]===undefined?'—':(stick[i]*100).toFixed(1)+'%'}</dd></div>)}
    </dl></div>
  </div>;
  const plot=expanded=><RangePlot geometry={g} offset={offset} setOffset={move} mode={mode}
    width={focus?detailSpan:expanded?w:span} height={focus?detailSpan:expanded?h:span} center={center}
    disabled={disabled||(!expanded&&observing)} observation={expanded} detail={focus}
    points={showPoints?points:null} setPoints={setPoints}/>;
  return <Dialog.Root open={observing} onOpenChange={observe}>
    <aside className="aside scenario-preview">
      <div>
        <div className="preview-heading"><h2>{mode==='acquire'?'抓取范围':'跟随范围'}</h2>
          {showModeSwitch&&<Select aria-label="预览阶段" value={mode} onChange={e=>setMode(e.target.value)}>
            <option value="acquire">首次瞄准</option><option value="follow">持续跟随</option></Select>}
          <Dialog.Trigger asChild><button className="icon-button quiet" aria-label="打开观察窗口" title="放大观察同一场景" disabled={disabled||!g}><Maximize2 size={16}/></button></Dialog.Trigger>
        </div>
        {controls(false)}{plot(false)}
        <p className="scenario-scale">{focus?'目标细节 · 局部放大':'范围全景 · 等比显示'}{g?` · 目标高 ${g.body_height.toFixed(1)} px`:''}
          {!focus&&g&&g.body_height/span*240<18&&<button className="quiet" onClick={()=>setFocus(true)}>目标过小，放大查看</button>}
        </p>
        {error&&<p className="inline-error" role="alert">{error}</p>}
        {coordinates()}{positions()}{settings(false)}
      </div>{readout()}
    </aside>
    <Dialog.Portal><Dialog.Overlay className="dialog-overlay"/>
      <Dialog.Content className="dialog-content observation-window scenario-window">
        <Dialog.Title>范围观察</Dialog.Title>
        <Dialog.Description>与主预览共享姿态、位置和当前参数。拖动目标或用方向键调整，Shift 每次移动 10 px。</Dialog.Description>
        <Dialog.Close className="icon-button dialog-close" aria-label="关闭观察窗口"><X size={18}/></Dialog.Close>
        <fieldset className="observation-controls" disabled={disabled}>
          <div className="observation-toolbar"><span>采集范围 <strong>{w} × {h}</strong></span>
            <Select aria-label="观察阶段" value={mode} onChange={e=>setMode(e.target.value)}><option value="acquire">首次瞄准</option><option value="follow">持续跟随</option></Select></div>
          <div className="scenario-observation-layout"><div>{plot(true)}
            <div className="observation-legend"><span className={mode==='acquire'?'active':''}>抓取半径 {g?.radius.toFixed(1)} px</span><span className={mode==='follow'?'active':''}>跟随半径 {g?.follow_radius.toFixed(1)} px</span></div>
            {coordinates()}{positions()}{readout()}
          </div><div className="scenario-sidebar">{controls(true)}{settings(true)}
            <details className="reference-settings"><summary>选点探索</summary>
              <label className="pose-toggle"><input type="checkbox" checked={showPoints} onChange={e=>setShowPoints(e.target.checked)}/>显示并调整参考点</label>
              <p className="note">金色圆点可拖动或用方向键调整。蓝色目标点仍由当前几何规则计算；参考点是手工示意，未接入 pose 模型。</p>
              <button onClick={()=>setPoints(referencePoints(pose))}>恢复参考点</button>
              <textarea readOnly aria-label="演示参考点 JSON" value={JSON.stringify({source:'manual-demo-points',pose,coordinate_space:'normalized-body-box',points},null,2)}/>
            </details>
            {error&&<p className="inline-error" role="alert">{error}</p>}
          </div></div>
        </fieldset>
      </Dialog.Content>
    </Dialog.Portal>
  </Dialog.Root>;
});
