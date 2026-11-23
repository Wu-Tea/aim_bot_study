add_library(vision_native_core STATIC
    src/build_family.cpp
    src/color_readback.cpp
    src/dxgi_capture.cpp
    src/qpc_steady_clock.cpp
    src/present_interval_contract.cpp
    src/engine_io.cpp
    src/preprocess.cu
    src/resize_contract.cpp
    src/target_selector.cpp
    src/target_decision_policy.cpp
    src/cue_identity.cpp
    src/cue_acquisition_policy.cpp
    src/target_selector_fusion.cpp
    src/tensorrt_engine.cpp
    src/tensorrt_inspector.cpp
    src/vision_engine.cpp)
target_include_directories(vision_native_core PUBLIC
    include
    ${PROJECT_SOURCE_DIR}
    PRIVATE "${TensorRT_INCLUDE_DIR}")
target_compile_definitions(vision_native_core PUBLIC VISION_BUILD_FAMILY_MODERN=1)
target_compile_definitions(vision_native_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
set_target_properties(vision_native_core PROPERTIES
    CUDA_SEPARABLE_COMPILATION OFF
    CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
target_link_libraries(vision_native_core PUBLIC
    CUDA::cudart
    ${TensorRT_LIBS}
    d3d11
    dxgi)

option(NATIVE_ADS_SCENE_MOTION "Use background flow for horizontal ADS acquisition" OFF)
if(NATIVE_ADS_SCENE_MOTION)
    set(NATIVE_OPENCV_ROOT "" CACHE PATH "OpenCV SDK containing include and lib/Win64")
    find_path(ADS_CV_INCLUDE opencv2/video/tracking.hpp HINTS "${NATIVE_OPENCV_ROOT}/include" REQUIRED)
    find_library(ADS_CV_LIB NAMES opencv_world455 HINTS "${NATIVE_OPENCV_ROOT}/lib/Win64" REQUIRED)
    target_sources(vision_native_core PRIVATE src/scene_motion_estimator.cpp)
    target_compile_definitions(vision_native_core PRIVATE NATIVE_ADS_SCENE_MOTION)
    target_include_directories(vision_native_core PRIVATE "${ADS_CV_INCLUDE}")
    target_link_libraries(vision_native_core PUBLIC "${ADS_CV_LIB}")
endif()
