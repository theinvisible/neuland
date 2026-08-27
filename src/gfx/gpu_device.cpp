#include "gfx/gpu_device.h"

#include "core/log.h"

#include <SDL3/SDL.h>

namespace anno::gfx {

bool GpuDevice::init(SDL_Window* window, bool vsync) {
    win_ = window;
#ifdef NDEBUG
    const bool debugMode = false;
#else
    const bool debugMode = true;
#endif
    dev_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL, debugMode, nullptr);
    if (!dev_) {
        log::error("SDL_CreateGPUDevice failed: {}", SDL_GetError());
        return false;
    }
    if (!SDL_ClaimWindowForGPUDevice(dev_, win_)) {
        log::error("SDL_ClaimWindowForGPUDevice failed: {}", SDL_GetError());
        return false;
    }

    SDL_GPUPresentMode present = SDL_GPU_PRESENTMODE_VSYNC;
    if (!vsync) {
        if (SDL_WindowSupportsGPUPresentMode(dev_, win_, SDL_GPU_PRESENTMODE_MAILBOX))
            present = SDL_GPU_PRESENTMODE_MAILBOX;
        else if (SDL_WindowSupportsGPUPresentMode(dev_, win_, SDL_GPU_PRESENTMODE_IMMEDIATE))
            present = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
    if (!SDL_SetGPUSwapchainParameters(dev_, win_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, present))
        log::warn("SDL_SetGPUSwapchainParameters failed: {}", SDL_GetError());

    log::info("GPU device: driver={} swapchainFormat={} present={}", driver(),
              static_cast<int>(swapchainFormat()), static_cast<int>(present));
    return true;
}

void GpuDevice::shutdown() {
    if (dev_) {
        SDL_WaitForGPUIdle(dev_);
        if (win_) SDL_ReleaseWindowFromGPUDevice(dev_, win_);
        SDL_DestroyGPUDevice(dev_);
    }
    dev_ = nullptr;
    win_ = nullptr;
}

bool GpuDevice::beginFrame(Frame& f) {
    f = {};
    f.cmd = SDL_AcquireGPUCommandBuffer(dev_);
    if (!f.cmd) {
        log::error("SDL_AcquireGPUCommandBuffer failed: {}", SDL_GetError());
        return false;
    }
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(f.cmd, win_, &f.swapchain, &f.width, &f.height)) {
        log::error("SDL_WaitAndAcquireGPUSwapchainTexture failed: {}", SDL_GetError());
        SDL_CancelGPUCommandBuffer(f.cmd);
        f.cmd = nullptr;
        return false;
    }
    if (!f.swapchain) { // minimiert
        SDL_CancelGPUCommandBuffer(f.cmd);
        f.cmd = nullptr;
        return false;
    }
    return true;
}

void GpuDevice::beginMainPass(Frame& f, SDL_FColor clear) {
    SDL_GPUColorTargetInfo target{};
    target.texture = f.swapchain;
    target.clear_color = clear;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    f.pass = SDL_BeginGPURenderPass(f.cmd, &target, 1, nullptr);
}

void GpuDevice::endMainPass(Frame& f) {
    SDL_EndGPURenderPass(f.pass);
    f.pass = nullptr;
}

void GpuDevice::endFrame(Frame& f) {
    SDL_SubmitGPUCommandBuffer(f.cmd);
    f = {};
}

SDL_GPUTextureFormat GpuDevice::swapchainFormat() const {
    return SDL_GetGPUSwapchainTextureFormat(dev_, win_);
}

const char* GpuDevice::driver() const {
    return SDL_GetGPUDeviceDriver(dev_);
}

} // namespace anno::gfx
