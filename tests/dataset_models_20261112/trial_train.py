"""One offline fine-tuning run; no desktop/runtime integration."""
from pathlib import Path
import os,json
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/finals-trial-20261112'
os.environ['YOLO_CONFIG_DIR']=str(OUT/'ultralytics-config');os.environ['YOLO_AUTOINSTALL']='false'
os.environ['CUBLAS_WORKSPACE_CONFIG']=':4096:8'
from ultralytics import YOLO
from ultralytics.models.yolo.detect import DetectionTrainer
class FixedTensorTrainer(DetectionTrainer):
    def build_dataset(self,img_path,mode='train',batch=None):
        ds=super().build_dataset(img_path,mode,batch)
        assert ds.rect
        ds.batch_shapes[:]=[384,480]
        return ds
    def preprocess_batch(self,batch):
        result=super().preprocess_batch(batch)
        assert tuple(result['img'].shape[-2:])==(384,480)
        return result
if __name__=='__main__':
    assert not any((OUT/p).exists() for p in ['train/results.csv','train/weights/best.pt','train/weights/last.pt']),'refuse completed or partial training overwrite'
    args=dict(data=str(OUT/'dataset/data.yaml'),epochs=16,patience=6,imgsz=480,batch=16,device=0,workers=0,
        project=str(OUT),name='train',exist_ok=True,optimizer='AdamW',lr0=.0002,lrf=.2,weight_decay=.0005,
        warmup_epochs=1,warmup_bias_lr=.0002,freeze=10,seed=20261112,deterministic=True,rect=True,
        mosaic=0,mixup=0,cutmix=0,copy_paste=0,close_mosaic=0,scale=.10,translate=.03,
        hsv_h=.01,hsv_s=.35,hsv_v=.2,fliplr=.5,flipud=0,degrees=0,shear=0,perspective=0,
        amp=False,cache=False,plots=False,save=True,save_period=-1,val=True,verbose=False)
    (OUT/'training-plan.json').write_text(json.dumps({'source':str(ROOT/'models/archive/general/cod-body-20260604/best.pt'),'args':args,
        'fixed_tensor':[384,480],'selection':'Ultralytics best validation mAP50-95; test not used for selection',
        'note':'FP32 training avoids implicit AMP check/download; deployed candidate remains FP16. One bounded pilot.'},indent=2))
    YOLO(str(ROOT/'models/archive/general/cod-body-20260604/best.pt')).train(trainer=FixedTensorTrainer,**args)
    print('TRAINING_COMPLETE',flush=True)
