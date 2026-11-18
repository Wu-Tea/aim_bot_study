import standingImage from './assets/poses/standing.webp';
import crouchingImage from './assets/poses/crouching.png';
import proneImage from './assets/poses/wide.png';
import runLeftImage from './assets/poses/run_left.png';
import runRightImage from './assets/poses/run_right.png';

export const POSES = { standing:'站立', crouching:'蹲姿', wide:'卧姿', run_left:'向左跑动（侧身）', run_right:'向右跑动（侧身）' };
// Crop rectangles discard only transparent padding at display time. Full-body
// images retain their aspect ratio; no body-part deformation or image slicing.
export const POSE_ASSETS = {
  standing: {src:standingImage,size:[872,1802],crop:[98,66,672,1650]},
  crouching: {src:crouchingImage,size:[1312,1199],crop:[285,81,742,1066]},
  wide: {src:proneImage,size:[1774,887],crop:[30,190,1716,545]},
  run_left: {src:runLeftImage,size:[1536,1024],crop:[422,22,707,977]},
  run_right: {src:runRightImage,size:[1536,1024],crop:[322,17,743,987]},
};
export const JOINTS = {
  head:'头部',neck:'颈部',chest:'胸部',waist:'腰部',pelvis:'骨盆',
  leftShoulder:'左肩',rightShoulder:'右肩',leftElbow:'左肘',rightElbow:'右肘',
  leftWrist:'左腕',rightWrist:'右腕',leftHip:'左髋',rightHip:'右髋',
  leftKnee:'左膝',rightKnee:'右膝',leftAnkle:'左踝',rightAnkle:'右踝',
};
// Hand-authored reference markers, normalized to the crop. These are editable
// discussion aids, not inferred landmarks, visibility or training annotations.
const points = {
  standing:[[.5,.07],[.5,.157],[.5,.27],[.5,.42],[.5,.49],[.72,.195],[.28,.195],[.84,.33],[.16,.33],[.94,.49],[.06,.49],[.64,.49],[.36,.49],[.66,.69],[.34,.69],[.66,.94],[.34,.94]],
  crouching:[[.64,.12],[.59,.25],[.54,.36],[.43,.53],[.42,.67],[.75,.29],[.35,.28],[.83,.52],[.15,.51],[.86,.62],[.42,.63],[.52,.61],[.28,.65],[.91,.62],[.16,.66],[.60,.91],[.09,.93]],
  wide:[[.115,.198],[.171,.38],[.232,.519],[.341,.631],[.456,.655],[.26,.44],[.151,.452],[.286,.848],[.16,.697],[.083,.931],[.045,.794],[.457,.725],[.48,.5],[.708,.694],[.696,.477],[.938,.664],[.868,.456]],
  run_left:[[.24,.08],[.31,.17],[.35,.28],[.40,.40],[.44,.49],[.34,.21],[.42,.21],[.25,.36],[.59,.25],[.07,.28],[.60,.41],[.47,.50],[.39,.49],[.59,.67],[.05,.55],[.94,.89],[.22,.77]],
  run_right:[[.76,.08],[.69,.17],[.65,.28],[.60,.40],[.56,.49],[.58,.21],[.66,.21],[.41,.25],[.75,.36],[.40,.41],[.93,.28],[.61,.49],[.53,.50],[.95,.55],[.41,.67],[.78,.77],[.06,.89]],
};
export function referencePoints(pose) {
  return Object.fromEntries(Object.keys(JOINTS).map((name,i)=>[name,[...points[pose][i]]]));
}
