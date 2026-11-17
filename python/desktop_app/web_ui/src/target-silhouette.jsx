import React, { useRef } from "react";
import { PoseImage } from "./pose-image";
import { JOINTS } from "./pose-assets";

// Fitting a demonstration pose to the native box never moves the native aim.
export function TargetSilhouette({ geometry: g, points, setPoints, disabled, stopMotion }) {
  const body=useRef(null),drag=useRef(null);
  const update=(name,x,y)=>setPoints(old=>({...old,[name]:[Math.max(0,Math.min(1,x)),Math.max(0,Math.min(1,y))]}));
  return <g ref={body} data-body="true" transform={`translate(${-g.aim[0]},${-g.aim[1]})`}>
    <g className="target-silhouette" data-pose={g.pose}>
      <PoseImage pose={g.pose} frame={{x:0,y:0,width:g.body_width,height:g.body_height}} />
    </g>
    <rect data-target-region="true" className="target-region-boundary"
      x={g.region[0]} y={g.region[1]} width={g.region[2] - g.region[0]} height={g.region[3] - g.region[1]}
      vectorEffect="non-scaling-stroke" />
    {points && <g className="reference-points">{Object.entries(points).map(([name,[x,y]])=><circle
      key={name} data-joint={name} cx={x*g.body_width} cy={y*g.body_height} r={g.body_height*.025}
      role="button" tabIndex={disabled?-1:0} aria-label={`调整${JOINTS[name]}参考点`}
      onPointerDown={event=>{
        if(disabled||event.button!==0)return;
        event.stopPropagation();event.preventDefault();stopMotion();event.currentTarget.focus();
        drag.current={name,id:event.pointerId};event.currentTarget.setPointerCapture(event.pointerId);
      }} onPointerMove={event=>{
        if(drag.current?.name!==name||drag.current.id!==event.pointerId)return;
        event.stopPropagation();
        const point=new DOMPoint(event.clientX,event.clientY).matrixTransform(body.current.getScreenCTM().inverse());
        update(name,point.x/g.body_width,point.y/g.body_height);
      }} onPointerUp={()=>{drag.current=null;}} onPointerCancel={()=>{drag.current=null;}} onLostPointerCapture={()=>{drag.current=null;}}
      onKeyDown={event=>{
        const delta={ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[event.key];
        if(disabled||!delta)return;
        event.preventDefault();event.stopPropagation();stopMotion();
        const step=event.shiftKey?.05:.005;
        update(name,x+delta[0]*step,y+delta[1]*step);
      }}/>)}</g>}
  </g>;
}
