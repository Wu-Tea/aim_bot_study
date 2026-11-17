import React, { memo } from 'react';
import { POSE_ASSETS } from './pose-assets';

export const PoseImage = memo(function PoseImage({pose,frame}) {
  const asset=POSE_ASSETS[pose];
  return <svg {...frame} data-pose-image={pose} viewBox={asset.crop.join(' ')}
    preserveAspectRatio="xMidYMid meet" overflow="hidden" aria-hidden="true" focusable="false">
    <image href={asset.src} width={asset.size[0]} height={asset.size[1]} />
  </svg>;
});
