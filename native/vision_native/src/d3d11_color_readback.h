#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>

namespace vision_native {

// Owned by the capture worker. Its fixed-size ROI and D3D device survive
// output-duplication rebuilds. Allocate the CPU-readable texture on first use.
class D3D11ColorReadback {
public:
    bool queue(ID3D11Texture2D* source) {
        if (!texture_) {
            if (allocation_failed_) return false;
            D3D11_TEXTURE2D_DESC desc{};
            source->GetDesc(&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            source->GetDevice(&device);
            if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture_))) {
                allocation_failed_ = true;
                return false;
            }
            device->GetImmediateContext(&context_);
        }
        context_->CopyResource(texture_.Get(), source);
        return true;
    }

    class View {
    public:
        View() = default;
        View(const View&) = delete;
        View& operator=(const View&) = delete;

        bool map(const D3D11ColorReadback& queued) {
            if (FAILED(queued.context_->Map(queued.texture_.Get(), 0, D3D11_MAP_READ, 0, &mapped_)))
                return false;
            owner_ = &queued;
            return true;
        }
        ~View() {
            if (owner_) owner_->context_->Unmap(owner_->texture_.Get(), 0);
        }
        const std::uint8_t* data() const { return static_cast<const std::uint8_t*>(mapped_.pData); }
        int pitch() const { return static_cast<int>(mapped_.RowPitch); }

    private:
        const D3D11ColorReadback* owner_ = nullptr;
        D3D11_MAPPED_SUBRESOURCE mapped_{};
    };

private:
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    bool allocation_failed_ = false;
};

} // namespace vision_native
