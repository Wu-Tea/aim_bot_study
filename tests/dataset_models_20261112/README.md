# Offline dataset/model comparison

No capture, controller, selector or personal configuration writes. The executable links the existing production TensorRT implementation. It does not train, replace models or restore a Python runtime.

Inputs (read only):

- `D:/datasets/The finals.v2i.yolo26` (2537 images, 320 square)
- `D:/datasets/MW4.v9-mw4v1.8.yolo26` (4764 images, 640 square)
- `models/archive/general/cod-body-20260604/best_480x384.engine`
- `models/archive/apex/expanded-20261005/apex_expanded_480x384.engine`

Run from repository root, using the existing Python environment with Pillow, numpy. No model checkpoint is loaded by Python.

1. `python tests/dataset_models_20261112/audit.py`
2. `python tests/dataset_models_20261112/prepare.py`
3. Configure/build this CMake directory into `runs/dataset-study-20261112/build`, x64 Release. CUDA/TensorRT paths follow the existing project environment.
4. `python tests/dataset_models_20261112/run.py`
5. `python tests/dataset_models_20261112/score.py`
6. `python tests/dataset_models_20261112/inspect_split.py`
7. `python tests/dataset_models_20261112/manual_audit.py`
8. `python tests/dataset_models_20261112/verify.py`

`run.py --timing-only` reruns only the alternating three timing rounds. Timing uses production confidence .4; accuracy exports at .01 and is scored at .4, with AP computed from the exported confidence range. Each process warms up 40 calls. All frames pass through the native BGRA CUDA-array preprocessing and 480x384 TensorRT engine. No image decode, file I/O, offline CPU letterbox or host-to-GPU upload is included in measured wall time; live capture, cue, selector, controller and game contention are not measured.

Main input: entire image resized preserving its *exported* aspect ratio and padded to 640x512, then native isotropic .75 downscale. This cannot undo THE FINALS' previous 320-square stretch. Additional MW4 input: center 640x512 crop of its 640-square source, no prior resizing. Ground truth follows the same affine transform. Targets with less than 50% of their annotated area remaining after crop are ignored, not scored as misses. Frames are not temporal tracking input.

Raw person class 0 is evaluated before friend/cue filtering. THE FINALS' five source classes are pooled ONLY for diagnostic person geometry scoring after visual sampling showed characters in each; their exact original taxonomy is not known. Class 4 examples include teammates. This is not a validated training class mapping. MW4 raw scores are invalid as whole-person accuracy: labels often cover only upper body and omit other visible characters. Do not call every unmatched prediction a false positive.

`manual_audit.py` records assistant visual estimates on a deterministic blind 48-image MW4 test sample (32 original positives + 16 empty-label frames). Fourteen nonstandard/ambiguous frames are excluded with reasons; 34 retained frames contain 34 visible character boxes. These approximate labels include teammates, use visible extent, are not independently adjudicated and must not be used as training ground truth. The corrected scores diagnose annotation mismatch, not game-wide accuracy or specialist training gains.

Outputs and config byte snapshots are local under `runs/dataset-study-20261112/`. Raw frame buffers occupy about 3.8 GB; originals stay in D:/datasets. No source data is changed. Dataset source licenses are in their README/data.yaml files.

See `docs/project/DATASET_MODEL_COMPARISON_20261112.md` for findings and limitations. No new model was trained, and no specialist improvement percentage can be inferred from this baseline alone.
