#include "vision_native/dxgi_capture.h"
#include "vision_native/capture_geometry.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <chrono>
#include <cstring>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace vision_native {
namespace {

using Microsoft::WRL::ComPtr;

uint64_t now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

std::string hresult_hex(HRESULT hr) {
    std::ostringstream out;
    out << "0x" << std::hex << static_cast<unsigned long>(hr);
    return out.str();
}

void check_hresult(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        throw std::runtime_error(std::string(what) + " failed: " + hresult_hex(hr));
    }
}

bool output_contains_origin(const DXGI_OUTPUT_DESC& desc) {
    const RECT& rect = desc.DesktopCoordinates;
    return rect.left <= 0 && rect.top <= 0 && rect.right > 0 && rect.bottom > 0;
}

} // namespace

struct DxgiRoiCapture::Impl {
    int requested_width = 0;
    int requested_height = 0;
    int requested_adapter_index = 0;
    int requested_output_index = -1;
    int timeout_ms = 0;

    int selected_adapter_index = 0;
    int selected_output_index = 0;
    int output_width = 0;
    int output_height = 0;
    int output_left = 0;
    int output_top = 0;
    int roi_left = 0;
    int roi_top = 0;
    uint64_t next_frame_id = 1;
    uint64_t qpc_frequency = 0;
    uint64_t next_calibration_id = 1;

    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput> output;
    ComPtr<IDXGIOutput1> output1;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> roi_texture;
    ComPtr<ID3D11Texture2D> staging_texture;

    Impl(int width, int height, int adapter_index, int output_index, int timeout)
        : requested_width(width),
          requested_height(height),
          requested_adapter_index(adapter_index),
          requested_output_index(output_index),
          timeout_ms(timeout) {
        if (requested_width <= 0 || requested_height <= 0) {
            throw std::runtime_error("DxgiRoiCapture width and height must be positive");
        }
        LARGE_INTEGER qpc_frequency_value{};
        if (QueryPerformanceFrequency(&qpc_frequency_value) &&
            qpc_frequency_value.QuadPart > 0) {
            qpc_frequency = static_cast<uint64_t>(
                qpc_frequency_value.QuadPart);
        }
        if (qpc_frequency == 0) {
            throw std::runtime_error("DXGI source presentation clock is unavailable");
        }
        initialize();
    }

    void initialize() {
        select_output();
        create_device();
        create_duplication();
        create_roi_texture();
    }

    void select_output() {
        ComPtr<IDXGIFactory1> factory;
        check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

        ComPtr<IDXGIAdapter1> current_adapter;
        for (UINT adapter_idx = 0; factory->EnumAdapters1(adapter_idx, &current_adapter) != DXGI_ERROR_NOT_FOUND; ++adapter_idx) {
            if (static_cast<int>(adapter_idx) != requested_adapter_index) {
                current_adapter.Reset();
                continue;
            }

            ComPtr<IDXGIOutput> first_attached;
            DXGI_OUTPUT_DESC first_desc{};
            int first_index = -1;

            ComPtr<IDXGIOutput> current_output;
            for (UINT output_idx = 0; current_adapter->EnumOutputs(output_idx, &current_output) != DXGI_ERROR_NOT_FOUND; ++output_idx) {
                DXGI_OUTPUT_DESC desc{};
                check_hresult(current_output->GetDesc(&desc), "IDXGIOutput::GetDesc");
                if (!desc.AttachedToDesktop) {
                    current_output.Reset();
                    continue;
                }

                const bool requested = requested_output_index >= 0 && static_cast<int>(output_idx) == requested_output_index;
                const bool primary_like = requested_output_index < 0 && output_contains_origin(desc);
                if (requested || primary_like) {
                    adapter = current_adapter;
                    output = current_output;
                    selected_adapter_index = static_cast<int>(adapter_idx);
                    selected_output_index = static_cast<int>(output_idx);
                    set_output_geometry(desc);
                    return;
                }

                if (first_index < 0) {
                    first_attached = current_output;
                    first_desc = desc;
                    first_index = static_cast<int>(output_idx);
                }
                current_output.Reset();
            }

            if (first_attached && requested_output_index < 0) {
                adapter = current_adapter;
                output = first_attached;
                selected_adapter_index = static_cast<int>(adapter_idx);
                selected_output_index = first_index;
                set_output_geometry(first_desc);
                return;
            }
        }

        throw std::runtime_error("no attached DXGI output found for requested adapter/output");
    }

    void set_output_geometry(const DXGI_OUTPUT_DESC& desc) {
        if (!desc.AttachedToDesktop ||
            (desc.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
             desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED)) {
            throw std::runtime_error("DXGI output is detached or requires unsupported image rotation");
        }
        const RECT& rect = desc.DesktopCoordinates;
        const auto geometry = centered_capture_geometry(
            requested_width, requested_height, rect.left, rect.top,
            rect.right - rect.left, rect.bottom - rect.top);
        output_left = geometry.output_left;
        output_top = geometry.output_top;
        output_width = geometry.output_width;
        output_height = geometry.output_height;
        roi_left = geometry.roi_left;
        roi_top = geometry.roi_top;
    }

    void create_device() {
        static constexpr D3D_FEATURE_LEVEL feature_levels[] = {
            D3D_FEATURE_LEVEL_12_1,
            D3D_FEATURE_LEVEL_12_0,
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
        };
        D3D_FEATURE_LEVEL selected_level{};
        check_hresult(
            D3D11CreateDevice(
                adapter.Get(),
                D3D_DRIVER_TYPE_UNKNOWN,
                nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                feature_levels,
                ARRAYSIZE(feature_levels),
                D3D11_SDK_VERSION,
                &device,
                &selected_level,
                &context),
            "D3D11CreateDevice");
    }

    void create_duplication() {
        check_hresult(output.As(&output1), "IDXGIOutput1 query");
        check_hresult(output1->DuplicateOutput(device.Get(), &duplication), "IDXGIOutput1::DuplicateOutput");
    }

    void create_roi_texture() {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(requested_width);
        desc.Height = static_cast<UINT>(requested_height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        check_hresult(device->CreateTexture2D(&desc, nullptr, &roi_texture), "ID3D11Device::CreateTexture2D ROI");
    }

    void rebuild_duplication() {
        duplication.Reset();
        output1.Reset();
        // Refresh selection and desktop geometry together. The fixed-size ROI
        // texture/device stay alive, preserving their CUDA registration.
        select_output();
        create_duplication();
    }

    DxgiCaptureMetadata empty_metadata(
        float acquire_ms = 0.0f,
        uint64_t acquire_begin_ns = 0,
        uint64_t acquire_complete_ns = 0,
        pipeline_contract::CaptureCallTimestamps calls = {}) const {
        DxgiCaptureMetadata metadata;
        metadata.capture_calls = calls;
        metadata.updated = false;
        metadata.frame.width = requested_width;
        metadata.frame.height = requested_height;
        metadata.frame.format = PixelFormat::BGRA8;
        metadata.frame.memory_kind = MemoryKind::D3D11Texture;
        metadata.roi_left = roi_left;
        metadata.roi_top = roi_top;
        metadata.output_left = output_left;
        metadata.output_top = output_top;
        metadata.output_width = output_width;
        metadata.output_height = output_height;
        metadata.adapter_index = selected_adapter_index;
        metadata.output_index = selected_output_index;
        metadata.acquire_ms = acquire_ms;
        metadata.capture_acquire_begin_ns = acquire_begin_ns;
        metadata.capture_acquire_complete_ns = acquire_complete_ns;
        metadata.frame.capture_acquire_begin_ns = acquire_begin_ns;
        metadata.frame.capture_acquire_complete_ns = acquire_complete_ns;
        return metadata;
    }

    DxgiCaptureMetadata grab() {
        DXGI_OUTDUPL_FRAME_INFO frame_info{};
        ComPtr<IDXGIResource> desktop_resource;

        const uint64_t acquire_begin_ns = now_ns();
        HRESULT hr = duplication->AcquireNextFrame(static_cast<UINT>(timeout_ms), &frame_info, &desktop_resource);
        const uint64_t acquire_complete_ns = now_ns();
        const float acquire_elapsed = static_cast<float>(acquire_complete_ns - acquire_begin_ns) / 1'000'000.f;

        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            return empty_metadata(
                acquire_elapsed, acquire_begin_ns, acquire_complete_ns);
        }
        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) {
            rebuild_duplication();
            return empty_metadata(
                acquire_elapsed, acquire_begin_ns, acquire_complete_ns);
        }
        check_hresult(hr, "IDXGIOutputDuplication::AcquireNextFrame");

        bool frame_acquired = true;
        pipeline_contract::CaptureCallTimestamps calls;
        const auto release_frame = [&] {
            calls.release_begin_ns = now_ns();
            duplication->ReleaseFrame();
            calls.release_return_ns = now_ns();
            frame_acquired = false;
        };
        try {
            if (!dxgi_has_new_desktop_image(
                    frame_info.LastPresentTime.QuadPart, frame_info.AccumulatedFrames)) {
                release_frame();
                return empty_metadata(acquire_elapsed, acquire_begin_ns, acquire_complete_ns, calls);
            }

            ComPtr<ID3D11Texture2D> desktop_texture;
            check_hresult(desktop_resource.As(&desktop_texture), "IDXGIResource texture query");
            D3D11_TEXTURE2D_DESC desktop_desc{};
            desktop_texture->GetDesc(&desktop_desc);
            if (desktop_desc.Width != static_cast<UINT>(output_width) ||
                desktop_desc.Height != static_cast<UINT>(output_height)) {
                // A mode transition can race output selection. Rebuild once
                // and publish no observation from mismatched geometry.
                release_frame();
                rebuild_duplication();
                return empty_metadata(acquire_elapsed, acquire_begin_ns, acquire_complete_ns, calls);
            }

            D3D11_BOX source_box{};
            source_box.left = static_cast<UINT>(roi_left);
            source_box.top = static_cast<UINT>(roi_top);
            source_box.front = 0;
            source_box.right = static_cast<UINT>(roi_left + requested_width);
            source_box.bottom = static_cast<UINT>(roi_top + requested_height);
            source_box.back = 1;

            calls.copy_begin_ns = now_ns();
            context->CopySubresourceRegion(
                roi_texture.Get(),
                0,
                0,
                0,
                0,
                desktop_texture.Get(),
                0,
                &source_box);
            calls.copy_return_ns = now_ns();
            context->Flush();
            calls.flush_return_ns = now_ns();

            release_frame();
            const uint64_t copy_complete_ns = calls.release_return_ns;

            DxgiCaptureMetadata metadata = empty_metadata(
                acquire_elapsed, acquire_begin_ns, acquire_complete_ns, calls);
            metadata.updated = true;
            metadata.frame.frame_id = next_frame_id++;
            metadata.capture_copy_complete_ns = copy_complete_ns;
            metadata.frame.capture_copy_complete_ns = copy_complete_ns;
            metadata.frame.captured_at_ns = copy_complete_ns;
            metadata.accumulated_frames = frame_info.AccumulatedFrames;
            metadata.frame.accumulated_frames = frame_info.AccumulatedFrames;
            if (frame_info.LastPresentTime.QuadPart > 0 &&
                qpc_frequency != 0) {
                metadata.source_present_qpc = static_cast<uint64_t>(
                    frame_info.LastPresentTime.QuadPart);
                metadata.source_present_qpc_frequency = qpc_frequency;
                metadata.source_present_available = true;
                metadata.frame.source_present_qpc = metadata.source_present_qpc;
                metadata.frame.source_present_qpc_frequency = qpc_frequency;
                metadata.frame.source_present_available = true;

                // LastPresentTime is a raw DXGI QPC value. Calibrate at this
                // same capture code point; the result timestamp remains a
                // separate inference-stage value and is never substituted.
                const auto calibration = QpcSteadyClockCalibration::capture(
                    qpc_frequency, next_calibration_id++);
                metadata.source_present_calibration_id = calibration.calibration_id;
                metadata.source_present_calibration_uncertainty_ns =
                    calibration.uncertainty_ns;
                uint64_t mapped_present_ns = 0;
                uint64_t mapping_uncertainty_ns = 0;
                if (calibration.map_qpc_to_steady(
                        metadata.source_present_qpc,
                        metadata.source_present_qpc_frequency,
                        &mapped_present_ns,
                        &mapping_uncertainty_ns)) {
                    metadata.source_present_steady_ns = mapped_present_ns;
                    metadata.source_present_calibration_uncertainty_ns =
                        mapping_uncertainty_ns;
                    metadata.source_present_steady_available = true;
                }
                metadata.frame.source_present_steady_ns =
                    metadata.source_present_steady_ns;
                metadata.frame.source_present_calibration_id =
                    metadata.source_present_calibration_id;
                metadata.frame.source_present_calibration_uncertainty_ns =
                    metadata.source_present_calibration_uncertainty_ns;
                metadata.frame.source_present_steady_available =
                    metadata.source_present_steady_available;
            }
            metadata.frame.width = requested_width;
            metadata.frame.height = requested_height;
            metadata.frame.format = PixelFormat::BGRA8;
            metadata.frame.memory_kind = MemoryKind::D3D11Texture;
            metadata.frame.row_pitch = 0;
            metadata.frame.data = roi_texture.Get();
            metadata.copy_ms = static_cast<float>(calls.flush_return_ns - calls.copy_begin_ns) / 1'000'000.f;
            return metadata;
        } catch (...) {
            if (frame_acquired) {
                duplication->ReleaseFrame();
            }
            throw;
        }
    }

    std::vector<std::uint8_t> readback_bgra() {
        if (!roi_texture) {
            throw std::runtime_error("DXGI ROI texture is unavailable for readback");
        }
        if (!staging_texture) {
            D3D11_TEXTURE2D_DESC desc{};
            roi_texture->GetDesc(&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            check_hresult(
                device->CreateTexture2D(&desc, nullptr, &staging_texture),
                "ID3D11Device::CreateTexture2D staging");
        }

        context->CopyResource(staging_texture.Get(), roi_texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(
            context->Map(staging_texture.Get(), 0, D3D11_MAP_READ, 0, &mapped),
            "ID3D11DeviceContext::Map staging");

        const std::size_t packed_row_bytes =
            static_cast<std::size_t>(requested_width) * 4u;
        std::vector<std::uint8_t> pixels(
            packed_row_bytes * static_cast<std::size_t>(requested_height));
        const auto* source = static_cast<const std::uint8_t*>(mapped.pData);
        for (int row = 0; row < requested_height; ++row) {
            std::memcpy(
                pixels.data() + static_cast<std::size_t>(row) * packed_row_bytes,
                source + static_cast<std::size_t>(row) * mapped.RowPitch,
                packed_row_bytes);
        }
        context->Unmap(staging_texture.Get(), 0);
        return pixels;
    }
};

DxgiRoiCapture::DxgiRoiCapture(
    int width,
    int height,
    int adapter_index,
    int output_index,
    int timeout_ms)
    : impl_(std::make_unique<Impl>(width, height, adapter_index, output_index, timeout_ms)) {}

DxgiRoiCapture::~DxgiRoiCapture() = default;

DxgiCaptureMetadata DxgiRoiCapture::grab() {
    return impl_->grab();
}

std::vector<std::uint8_t> DxgiRoiCapture::readback_bgra() {
    return impl_->readback_bgra();
}

int DxgiRoiCapture::width() const {
    return impl_->requested_width;
}

int DxgiRoiCapture::height() const {
    return impl_->requested_height;
}

int DxgiRoiCapture::output_width() const {
    return impl_->output_width;
}

int DxgiRoiCapture::output_height() const {
    return impl_->output_height;
}

int DxgiRoiCapture::output_left() const {
    return impl_->output_left;
}

int DxgiRoiCapture::output_top() const {
    return impl_->output_top;
}

int DxgiRoiCapture::roi_left() const {
    return impl_->roi_left;
}

int DxgiRoiCapture::roi_top() const {
    return impl_->roi_top;
}

void* DxgiRoiCapture::d3d11_device() const {
    return impl_->device.Get();
}

void* DxgiRoiCapture::texture() const {
    return impl_->roi_texture.Get();
}

} // namespace vision_native
