import { Select } from "./controls";
import React, { useState, useEffect, useRef, useMemo, memo } from "react";
import { rpc } from "./bridge";
import { Dialog } from "radix-ui";
import { X, Play, Pause, RotateCcw } from "lucide-react";
import { RangePlot } from "./range-plot";
import { POSES, POSE_ASSETS, referencePoints } from "./pose-assets";
import { material } from "./materials";

function ActualSizeDialog({ geometry, dimensions, offset, move, mode, disabled }) {
  const readViewport = () => [window.innerWidth, window.innerHeight, window.devicePixelRatio];
  const [[viewportWidth, viewportHeight, ratio], setViewport] = useState(readViewport);
  useEffect(() => {
    const update = () => setViewport(readViewport());
    const resolution = window.matchMedia(`(resolution: ${ratio}dppx)`);
    window.addEventListener("resize", update);
    resolution.addEventListener("change", update);
    return () => {
      window.removeEventListener("resize", update);
      resolution.removeEventListener("change", update);
    };
  }, [ratio]);
  const { width, height } = geometry;
  const scale = Math.min(1, Math.max(1, viewportWidth - 82) * ratio / width,
    Math.max(1, viewportHeight - 160) * ratio / height);
  const actualWidth = width * scale / ratio;
  return <Dialog.Portal>
    <Dialog.Overlay className="dialog-overlay" />
    <Dialog.Content className="dialog-content actual-size-window" style={{"--actual-width": `${actualWidth}px`}}
      {...material("overlay")}>
      <Dialog.Title>识别与采集大小</Dialog.Title>
      <Dialog.Description className="sr-only">可拖动目标或用方向键调整目标位置。</Dialog.Description>
      <Dialog.Close className="icon-button dialog-close" aria-label="关闭实际大小窗口"><X size={18}/></Dialog.Close>
      {dimensions}
      <RangePlot geometry={geometry} offset={offset} setOffset={move} mode={mode}
        width={width} height={height} disabled={disabled} observation actualWidth={actualWidth} />
      {scale < 1 && <p className="actual-size-scale">显示比例 {(scale * 100).toFixed(1)}%</p>}
    </Dialog.Content>
  </Dialog.Portal>;
}

function OffsetInput({ label, value, limit, onChange }) {
  const [text,setText]=useState(null);
  return <label>{label}<span className="scene-coordinate"><input type="number" step="any"
    min={-limit} max={limit} value={text??Number(value.toFixed(2))}
    onFocus={e=>setText(e.target.value)} onBlur={()=>setText(null)}
    onChange={e=>{
      setText(e.target.value);
      if(Number.isFinite(e.target.valueAsNumber))onChange(e.target.valueAsNumber);
    }}/> px</span></label>;
}

export const Preview = memo(function Preview({valuesJson,modelWidth,modelHeight,disabled,mode,setMode,active=true,detailed=false,onOpenDetails}) {
  const [height,setHeight]=useState(22),[pose,setPose]=useState('standing');
  const [offset,setOffset]=useState([70,0]),[geometry,setGeometry]=useState(null),[error,setError]=useState('');
  const [observing,setObserving]=useState(false),[focus,setFocus]=useState(false);
  const [playing,setPlaying]=useState(false),[speed,setSpeed]=useState(100);
  const [showPoints,setShowPoints]=useState(false),[points,setPoints]=useState(()=>referencePoints('standing'));
  const currentOffset=useRef(offset),request=useRef(0);
  currentOffset.current=offset;
  const [sampleOffset,setSampleOffset]=useState(offset);
  const [px,requestY]=playing?offset:sampleOffset;
  const requestX=playing?0:px;
  const sceneKey=useMemo(()=>JSON.stringify([valuesJson,mode,height,pose,playing]),[valuesJson,mode,height,pose,playing]);
  const key=useMemo(()=>sceneKey+"/"+requestX+"/"+requestY,[sceneKey,requestX,requestY]);
  const needsSample=active && !playing && offset!==sampleOffset && (geometry?.key===key || !!error);
  // Sample the latest pointer position during a drag, including the final release.
  useEffect(()=>{
    if(!needsSample)return;
    const timer=setTimeout(()=>setSampleOffset(currentOffset.current),90);
    return ()=>clearTimeout(timer);
  },[needsSample,sampleOffset]);
  useEffect(()=>{
    if(!active || geometry?.key===key)return;
    let alive=true;
    const serial=++request.current;
    const timer=setTimeout(()=>{
      const asset=POSE_ASSETS[pose];
      rpc('geometry',{values:JSON.parse(valuesJson),mode,height,pose,offset:[requestX,requestY],
        body_aspect:asset.crop[2]/asset.crop[3],motion:playing}).then(g=>{
        if(alive && serial===request.current){setGeometry({...g,pose,key,sceneKey});setError('');}
      }).catch(e=>{if(alive && serial===request.current){setGeometry(null);setPlaying(false);setObserving(false);setError(e.message);}});
    },serial===1||geometry?.sceneKey===sceneKey?0:60);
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
  useEffect(()=>{if(!detailed)setPlaying(false);},[detailed]);
  const move=value=>{setPlaying(false);setOffset(value);};
  const changePose=value=>{setPlaying(false);setPose(value);setPoints(referencePoints(value));};
  const g=geometry,w=g?.width??640,h=g?.height??512,pending=g?.key!==key;
  const radius=g?(mode==='acquire'?g.radius:g.follow_radius):150;
  const rangeName=mode==='acquire'?'定位抓取':'跟枪抓取';
  const sample=g?.samples?.[Math.max(0,Math.min(160,Math.round((offset[0]/w+.5)*160)))];
  const stick=playing?sample?.stick:g?.stick;
  const admitted=g?.admission[mode==='acquire'?'pickup':'tracking'];
  const distance=Math.hypot(...offset);
  const inside=distance<=radius+1e-8;
  const state=!g?'正在计算':!admitted?'尺寸不满足条件':!inside?'范围外':'范围内';
  // The compact plot must keep its scale while the pointer crosses the range boundary.
  const demoHeight = Math.max(radius*2.8,h,w*0.75);
  const appliedStick = g?.sceneKey === sceneKey ? (admitted && inside ? stick : [0,0]) : null;
  const detailSpan=Math.max(g?.body_width??40,g?.body_height??100)*1.35;
  // Keep the overview scale when comparing crops below the default capture size.
  const observationWidth=focus?detailSpan:Math.max(640,w);
  const observationHeight=focus?detailSpan:Math.max(512,h);
  const center=focus&&g?[offset[0]-g.aim[0]+g.body_width/2,offset[1]-g.aim[1]+g.body_height/2]:[0,0];
  const playback=()=><div className="scenario-motion">
      <button disabled={disabled||!g||!!error} aria-pressed={playing} onClick={()=>setPlaying(v=>!v)}>
        {playing?<Pause size={16}/>:<Play size={16}/>} {playing?'暂停移动':'播放移动'}
      </button>
      <Select aria-label="目标移动速度" value={speed} onChange={e=>setSpeed(Number(e.target.value))}>
        <option value="50">50 px/s</option><option value="100">100 px/s</option><option value="200">200 px/s</option>
      </Select>
      <button className="icon-button quiet" aria-label="复位目标" title="复位目标" onClick={()=>move([70,0])}><RotateCcw size={16}/></button>
  </div>;
  const setDistance=next=>move(distance?offset.map(value=>value/distance*next):[next,0]);
  const positions=()=><div className="preview-positions">
    {[[0,'准星中心'],[.15,'半径 15%'],[.5,'半径 50%'],[1,'范围边缘']].map(([fraction,label])=><button key={label} disabled={disabled||!g}
      title={`距准星 ${(radius*fraction).toFixed(1)} px`}
      aria-pressed={!!g && Math.abs(distance-radius*fraction)<0.05}
      onClick={()=>setDistance(radius*fraction)}>{label}</button>)}
  </div>;
  const readout=()=><section className="scene-result" aria-label="试算结果">
    <header><h3>试算结果</h3><span className="scenario-state" data-admitted={!!admitted} data-inside={inside}>
      {pending?'正在更新计算…':state}</span></header>
    <dl>
      <div><dt>距准星</dt><dd>{distance.toFixed(1)} <small>px</small></dd></div>
      {['预计横向推杆量','预计纵向推杆量'].map((label,i)=><div key={label}><dt>{label}</dt><dd data-response-axis={i}>
        {pending||!appliedStick?'—':(appliedStick[i]*100).toFixed(1)+'%'}</dd></div>)}
    </dl>
  </section>;
  const plot=expanded=><RangePlot geometry={g} offset={offset} setOffset={move} mode={mode}
    width={expanded?observationWidth:demoHeight*4/3} height={expanded?observationHeight:demoHeight}
    center={expanded?center:undefined} disabled={disabled} observation={expanded} detail={expanded&&focus}
    points={expanded&&showPoints?points:null} setPoints={setPoints}/>;
  const dimensions=<dl className="observation-dimensions" aria-label="场景尺寸">
    <div><dt>采集画面</dt><dd>{g?`${w} × ${h} px`:'—'}</dd></div>
    <div><dt>模型输入</dt><dd>{modelWidth&&modelHeight?`${modelWidth} × ${modelHeight} px`:'未绑定模型'}</dd></div>
    <div><dt>抓取半径</dt><dd>{g?`${radius.toFixed(1)} px`:'—'}</dd></div>
  </dl>;
  const decisions=()=><details className="decision-panel" aria-label="当前规则判断">
    <summary>抓取条件</summary>
    <ol className="decision-list">
      <li><div><strong>模拟人物边框</strong><span>{g?`${g.body_width.toFixed(1)} × ${g.body_height.toFixed(1)} px`:'—'}</span></div></li>
      <li data-pass={!!admitted}><div><strong>目标尺寸</strong><span>{pending?'计算中':admitted?'符合条件':'不符合条件'}</span></div></li>
      <li data-pass={inside}><div><strong>距离 / 半径</strong><span>{Math.hypot(...offset).toFixed(1)} {inside?'≤':'>'} {radius.toFixed(1)} px</span></div></li>
      <li><div><strong>瞄点相对人物边框左上角</strong><span>{g?`(${g.aim[0].toFixed(1)}, ${g.aim[1].toFixed(1)}) px`:'—'}</span></div></li>
    </ol>
    <p className="decision-scope">试算只使用当前输出上限和响应时间。人物边框与瞄点由场景参数生成。</p>
  </details>;
  const details = (
    <fieldset className="observation-controls" disabled={disabled}>
      <div className="scenario-observation-layout">
        <section className="algorithm-stage" {...material("card")} aria-label="预览场景">
          <div className="observation-toolbar">
              <Select aria-label="抓取阶段" value={mode} onChange={e => setMode(e.target.value)}>
                <option value="acquire">定位抓取</option>
                <option value="follow">跟枪抓取</option>
              </Select>
            <div className="observation-actions">
              <Select aria-label="预览视图" value={focus?'detail':'overview'} onChange={e=>setFocus(e.target.value==='detail')}>
                <option value="overview">完整范围</option><option value="detail">放大目标</option>
              </Select>
              <Dialog.Trigger asChild>
                <button className="quiet actual-size-trigger" disabled={disabled||!g}>查看实际大小</button>
              </Dialog.Trigger>
            </div>
          </div>
          {dimensions}
          {plot(true)}
          <div className="observation-legend">
            <span className={mode === 'acquire' ? 'active' : ''}>定位抓取范围{g && mode === 'follow' && ` · ${g.radius.toFixed(1)} px`}</span>
            <span className={mode === 'follow' ? 'active' : ''}>跟枪抓取范围{g && mode === 'acquire' && ` · ${g.follow_radius.toFixed(1)} px`}</span>
          </div>
          {error ? <p className="inline-error" role="alert">{error}</p> : readout()}
          {playback()}
          {decisions()}
        </section>
        <div className="scenario-sidebar">
          <section className="scenario-setup" {...material("card")}>
            <h3>目标设置</h3>
            <div className="scene-target-controls">
              <fieldset className="scene-poses">
                <legend>姿态</legend>
                <div>{Object.entries(POSES).map(([id,label])=><label key={id}>
                  <input type="radio" name="scene-pose" value={id} checked={pose===id} onChange={()=>changePose(id)}/>
                  <span>{label}</span>
                </label>)}</div>
              </fieldset>
              <label>目标高度<span>{height}% 画面高度</span>
                <input type="range" min="1" max="90" value={height} aria-label="目标高度" aria-valuetext={height+'% 画面高度'}
                  onChange={e=>{setPlaying(false);setHeight(Number(e.target.value));}}/></label>
            </div>
            <h3 className="position-title">相对准星的位置</h3>
            {positions()}
            <div className="preview-options scene-offsets">
              {['水平偏差','垂直偏差'].map((label,i)=><OffsetInput key={label} label={label} value={offset[i]}
                limit={(i?h:w)/2} onChange={v=>move(i?[offset[0],v]:[v,offset[1]])}/>)}
            </div>
            <details className="reference-settings">
              <summary>手动参考点</summary>
              <label className="pose-toggle"><input type="checkbox" checked={showPoints} onChange={e => setShowPoints(e.target.checked)} />显示并调整参考点</label>
              {showPoints && <>
                <p className="note">拖动参考点，或用方向键微调。</p>
                <button className="quiet" onClick={() => setPoints(referencePoints(pose))}>恢复参考点</button>
                <details className="reference-data">
                  <summary>参考点数据</summary>
                  <textarea readOnly aria-label="演示参考点 JSON" value={JSON.stringify({source:'manual-demo-points',pose,coordinate_space:'normalized-body-box',points},null,2)} />
                </details>
              </>}
            </details>
          </section>
        </div>
      </div>
    </fieldset>
  );
  if(!detailed)return <aside className="scenario-preview" {...material("card")}>
    <h2>{rangeName}范围</h2>
    {plot(false)}
    {error ? <p className="inline-error" role="alert">{error}</p> : <div className="compact-force" aria-label="预计摇杆输出">
      <span>预计摇杆输出</span>
      {["横向","纵向"].map((axis,i)=><span key={axis}>{axis} <strong data-response-axis={i}>
        {appliedStick ? (appliedStick[i]*100).toFixed(1)+"%" : "—"}
      </strong></span>)}
    </div>}
    <button className="preview-details-link quiet" onClick={onOpenDetails}>查看详情 <span aria-hidden="true">→</span></button>
  </aside>;
  return <Dialog.Root open={observing} onOpenChange={open=>{
    if(open)setPlaying(false);
    setObserving(open);
  }}>
    <section className="algorithm-workspace">{details}</section>
    {observing && g && <ActualSizeDialog geometry={g} dimensions={dimensions} offset={offset}
      move={move} mode={mode} disabled={disabled} />}
  </Dialog.Root>;
});
