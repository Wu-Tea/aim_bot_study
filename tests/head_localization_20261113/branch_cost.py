"""Latency feasibility ONLY: untrained auxiliary branch, never a deployable detector.

Preserves all original graph nodes/weights. Adds P3 Conv(64,16,3), ReLU,
Conv(16,4,1). Four dense channels are placeholders for learned localization /
confidence. Matching, calibration, head supervision and runtime integration are
NOT implemented here. Existing runtime process is not stopped or modified.
"""
from pathlib import Path
import os,time,json
import numpy as np
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/head-localization-20261113'
OUT.mkdir(parents=True,exist_ok=True)
handles=[os.add_dll_directory(p) for p in ['D:/env/TensorRT-10.15.1.29/lib','C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin']]
import onnx
from onnx import helper,numpy_helper,TensorProto
import tensorrt as trt
import torch
source=ROOT/'models/archive/candidates/thefinals-trial-20261112/candidate/person.onnx'
model=onnx.load(source);base_nodes=len(model.graph.node)
feature='/model.16/cv2/act/Mul_output_0'
assert any(feature in n.output for n in model.graph.node)
rng=np.random.default_rng(20261113)
for name,shape in [('headprobe_w1',(16,64,3,3)),('headprobe_b1',(16,)),('headprobe_w2',(4,16,1,1)),('headprobe_b2',(4,))]:
    data=(rng.standard_normal(shape)*.02).astype(np.float32)
    model.graph.initializer.append(numpy_helper.from_array(data,name))
model.graph.node.extend([
 helper.make_node('Conv',[feature,'headprobe_w1','headprobe_b1'],['headprobe_hidden'],name='headprobe_conv1',kernel_shape=[3,3],pads=[1,1,1,1]),
 helper.make_node('Relu',['headprobe_hidden'],['headprobe_relu'],name='headprobe_relu'),
 helper.make_node('Conv',['headprobe_relu','headprobe_w2','headprobe_b2'],['headprobe_map'],name='headprobe_conv2',kernel_shape=[1,1]),
])
model.graph.output.append(helper.make_tensor_value_info('headprobe_map',TensorProto.FLOAT,[1,4,48,60]))
onnx.checker.check_model(model)
dest=OUT/'UNTRAINED_cost_probe.onnx';onnx.save(model,dest)
logger=trt.Logger(trt.Logger.WARNING)
def build(path,kind):
    target=OUT/f'cost-{kind}.engine'
    if target.exists():return target
    builder=trt.Builder(logger);network=builder.create_network(0);parser=trt.OnnxParser(network,logger)
    if not parser.parse(path.read_bytes()):raise RuntimeError('\n'.join(str(parser.get_error(i)) for i in range(parser.num_errors)))
    config=builder.create_builder_config();config.set_flag(trt.BuilderFlag.FP16)
    config.set_memory_pool_limit(trt.MemoryPoolType.WORKSPACE,1<<30);config.max_aux_streams=0
    start=time.perf_counter();plan=builder.build_serialized_network(network,config)
    if plan is None:raise RuntimeError('build failed')
    target.write_bytes(bytes(plan));print('built',kind,round(time.perf_counter()-start,2),flush=True)
    return target
paths={k:build(p,k) for k,p in [('base',source),('branch',dest)]}
runtime=trt.Runtime(logger);torch.cuda.init();stream=torch.cuda.Stream()
# A fixed real input avoids claiming synthetic input is representative pixels.
from PIL import Image
# Read first 640x512 crop from the user's new video, identical HDR conversion.
import subprocess
vf='crop=640:512,zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=mobius:desat=0,zscale=t=bt709:m=bt709:r=full,scale=480:384,format=rgb24'
raw=subprocess.check_output(['ffmpeg','-v','error','-ss','0.75','-i','C:/Users/Administrator/Videos/NVIDIA/WinGDK/WinGDK 2026.11.13 - 01.02.25.14.mp4','-vf',vf,'-frames:v','1','-f','rawvideo','-'])
frame=np.frombuffer(raw,np.uint8).reshape(384,480,3).copy()
input_tensor=torch.from_numpy(frame).permute(2,0,1).unsqueeze(0).float().div(255).contiguous().cuda()
torch.cuda.synchronize()
models={}
for kind,path in paths.items():
    engine=runtime.deserialize_cuda_engine(path.read_bytes());ctx=engine.create_execution_context();buffers={};hosts={}
    for i in range(engine.num_io_tensors):
        name=engine.get_tensor_name(i);shape=tuple(engine.get_tensor_shape(name))
        assert engine.get_tensor_dtype(name)==trt.float32
        buffers[name]=input_tensor if engine.get_tensor_mode(name)==trt.TensorIOMode.INPUT else torch.empty(shape,device='cuda',dtype=torch.float32)
        ctx.set_tensor_address(name,buffers[name].data_ptr())
        if engine.get_tensor_mode(name)==trt.TensorIOMode.OUTPUT:hosts[name]=torch.empty(shape,pin_memory=True)
    for _ in range(30):assert ctx.execute_async_v3(stream.cuda_stream)
    stream.synchronize()
    # Capture execute + all output downloads like the production graph boundary.
    graph=torch.cuda.CUDAGraph()
    with torch.cuda.graph(graph,stream=stream):
        assert ctx.execute_async_v3(stream.cuda_stream)
        for name,host in hosts.items():host.copy_(buffers[name],non_blocking=True)
    models[kind]=(engine,ctx,buffers,hosts,graph)
def run(kind):
    graph=models[kind][-1];a=torch.cuda.Event(enable_timing=True);b=torch.cuda.Event(enable_timing=True)
    timings=[];wall=[]
    for i in range(360):
        t=time.perf_counter_ns()
        with torch.cuda.stream(stream):a.record();graph.replay();b.record()
        b.synchronize()
        if i>=40:timings.append(a.elapsed_time(b));wall.append((time.perf_counter_ns()-t)/1e6)
    return {'gpu_ms':dict(zip(['p50','p95','mean'],[float(np.median(timings)),float(np.percentile(timings,95)),float(np.mean(timings))])),
            'host_ms':dict(zip(['p50','p95','mean'],[float(np.median(wall)),float(np.percentile(wall,95)),float(np.mean(wall))]))}
runtime_during_timing=int(subprocess.check_output(['powershell','-NoProfile','-Command',"(Get-Process -Name cod_native_runtime -ErrorAction SilentlyContinue | Measure-Object).Count"],text=True).strip())>0
records=[]
for round in range(4):
    for kind in (['base','branch'] if round%2==0 else ['branch','base']):
        item={'round':round,'kind':kind,**run(kind)};records.append(item);print(json.dumps(item),flush=True)
# Weight preservation is verified on the graph; FP16 tactic choices may differ.
a=models['base'][3]['output0'].numpy();b=models['branch'][3]['output0'].numpy()
np.save(OUT/'cost-base-output.npy',a);np.save(OUT/'cost-branch-output.npy',b)
admitted_a=a[0][a[0,:,4]>=.2];admitted_b=b[0][b[0,:,4]>=.2]
matched_deltas=[]
for box in admitted_a:
    same_class=admitted_b[admitted_b[:,5]==box[5]]
    if len(same_class):matched_deltas.append(float(np.min(np.max(abs(same_class[:,:4]-box[:4]),axis=1))))
result={'warning':'UNTRAINED cost-only architecture; not a head detector or live latency acceptance',
        'background_runtime_present_during_timing':runtime_during_timing,'device':torch.cuda.get_device_name(),
        'added_parameters':16*64*9+16+4*16+4,'added_macs':48*60*(16*64*9+4*16),
        'added_output_bytes':4*48*60*4,'original_nodes':base_nodes,'added_nodes':3,
        'original_output_max_abs_diff_one_frame':float(np.max(abs(a-b))),
        'score_ge_02_counts':[len(admitted_a),len(admitted_b)],
        'score_ge_02_original_boxes':admitted_a.tolist(),
        'score_ge_02_augmented_boxes':admitted_b.tolist(),
        'score_ge_02_nearest_same_class_box_linf_px':matched_deltas,
        'timing_boundary':'CUDA graph inference plus pinned host output copy; excludes capture, preprocessing, matching and controller; background runtime not stopped',
        'rounds':records}
(OUT/'branch-cost.json').write_text(json.dumps(result,indent=2))
