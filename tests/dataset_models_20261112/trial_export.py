"""Export isolated copies, never overwrite active weights or engines."""
from pathlib import Path
import os,sys,shutil,json
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/finals-trial-20261112'
os.environ['YOLO_CONFIG_DIR']=str(OUT/'ultralytics-config')
os.environ['YOLO_AUTOINSTALL']='false'
handles=[os.add_dll_directory(p) for p in ['D:/env/TensorRT-10.15.1.29/lib','C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin']]
from ultralytics import YOLO
kind=sys.argv[1]
assert kind in ['base','candidate']
dest=ROOT/'models/archive/candidates/thefinals-trial-20261112'/kind
dest.mkdir(parents=True,exist_ok=True)
source=ROOT/'models/archive/general/cod-body-20260604/best.pt' if kind=='base' else OUT/'train/weights/best.pt'
weight=dest/'person.pt'
if weight.exists():assert weight.read_bytes()==source.read_bytes()
else:shutil.copy2(source,weight)
assert not weight.with_suffix('.engine').exists(),'refuse engine overwrite'
YOLO(str(weight)).export(format='engine',imgsz=[384,480],batch=1,device=0,half=True,dynamic=False,simplify=True,nms=False,workspace=4,verbose=False)
print('ISOLATED_EXPORT_COMPLETE',kind,flush=True)
