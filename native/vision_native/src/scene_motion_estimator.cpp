#include "scene_motion_estimator.h"
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/video/tracking.hpp>
#include <algorithm>
#include <cmath>

namespace vision_native {
SceneMotionEstimator::SceneMotionEstimator() { cv::setNumThreads(1); }
void SceneMotionEstimator::reset() { previous_frame_ = 0; }

pipeline_contract::SceneMotionX SceneMotionEstimator::observe(
    const DetectionBatch& batch, const std::uint8_t* bgra, int pitch) {
    pipeline_contract::SceneMotionX out;
    const int w=batch.frame_width, h=batch.frame_height;
    if (!bgra || w < 16 || h < 16 || pitch < w*4) { reset(); return out; }
    const cv::Size small(w/2,h/2);
    cv::Mat reduced, gray;
    cv::resize(cv::Mat(h,w,CV_8UC4,const_cast<std::uint8_t*>(bgra),pitch),
               reduced,small,0,0,cv::INTER_AREA);
    cv::cvtColor(reduced,gray,cv::COLOR_BGRA2GRAY);
    const int mask_bottom=small.height*155/256;
    if (previous_frame_ && previous_frame_ < batch.frame_id && previous_.size()==small) {
        std::vector<cv::Point2f> p,q,from,to;
        // Keep the neighbourhood of the last eligible row: one row each
        // for Sobel, the 3x3 covariance block and local maximum suppression.
        const int rows=std::min(small.height,mask_bottom+3);
        cv::goodFeaturesToTrack(previous_.rowRange(0,rows),p,100,.012,5,mask_.rowRange(0,rows));
        if (p.size()>=12) {
            std::vector<uchar> valid;
            std::vector<float> error;
            cv::calcOpticalFlowPyrLK(previous_,gray,p,q,valid,error,{15,15},2);
            for (size_t i=0;i<p.size();++i) if (valid[i] && error[i]<22.f) {
                from.push_back(p[i]); to.push_back(q[i]);
            }
            if (from.size()>=12) {
                cv::Mat inliers;
                const auto m=cv::estimateAffinePartial2D(from,to,inliers,cv::RANSAC,.85);
                if (!m.empty()) {
                    std::vector<cv::Point2f> accepted;
                    for (int i=0;i<static_cast<int>(from.size());++i)
                        if (inliers.at<uchar>(i)) accepted.push_back(from[i]);
                    const auto bounds=cv::boundingRect(accepted);
                    if (accepted.size()>=12 && accepted.size()>=.60*from.size() &&
                        bounds.width>=small.width*.5 && bounds.height>=small.height*.18) {
                        const double sx=double(w)/small.width,sy=double(h)/small.height;
                        out.previous_frame=previous_frame_;
                        out.scale_delta=float(m.at<double>(0,0)-1.);
                        out.cross_axis=float(m.at<double>(0,1)*sx/sy);
                        out.translation=float(out.scale_delta*w*.5 + out.cross_axis*h*.5 + m.at<double>(0,2)*sx);
                    }
                }
            }
        }
    }
    previous_=std::move(gray);
    previous_frame_=batch.frame_id;
    mask_.create(small,CV_8U); mask_.setTo(255);
    mask_.rowRange(mask_bottom,small.height).setTo(0);
    for (const auto& box:batch.detections) {
        const cv::Rect rect(cv::Point(int(box.x1*small.width/w)-6,int(box.y1*small.height/h)-6),
                            cv::Point(int(box.x2*small.width/w)+7,int(box.y2*small.height/h)+7));
        mask_(rect & cv::Rect({},small)).setTo(0);
    }
    return out;
}
}
