#include "gfx/outline_pass.h"

#include "core/log.h"
#include "gfx/shader.h"

namespace neuland::gfx {

namespace {
// cbuffer Outline in outline.frag.hlsl
struct Uniforms {
    f32 color[4];
    f32 texel[2];
    f32 radius;
    f32 pad0;
};
static_assert(sizeof(Uniforms) == 32);
} // namespace

bool OutlinePass::init(SDL_GPUDevice* dev, SDL_GPUTextureFormat swapchainFormat) {
    dev_ = dev;
    SDL_GPUShader* vs = loadShader(dev, "fullscreen.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    SDL_GPUShader* fs = loadShader(dev, "outline.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    if (vs && fs) {
        SDL_GPUColorTargetDescription target{};
        target.format = swapchainFormat;
        target.blend_state.enable_blend = true; // vormultipliziert, wie der Sprite-Batch
        target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs;
        info.fragment_shader = fs;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        pipeline_ = SDL_CreateGPUGraphicsPipeline(dev, &info);
    }
    if (vs) SDL_ReleaseGPUShader(dev, vs);
    if (fs) SDL_ReleaseGPUShader(dev, fs);
    SDL_GPUSamplerCreateInfo sinfo{};
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = SDL_CreateGPUSampler(dev, &sinfo);
    if (!pipeline_ || !sampler_) {
        log::error("outline pass failed: {}", SDL_GetError());
        return false;
    }
    return true;
}

void OutlinePass::shutdown() {
    if (!dev_) return;
    if (mask_) SDL_ReleaseGPUTexture(dev_, mask_);
    if (sampler_) SDL_ReleaseGPUSampler(dev_, sampler_);
    if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(dev_, pipeline_);
    mask_ = nullptr;
    sampler_ = nullptr;
    pipeline_ = nullptr;
    dev_ = nullptr;
    w_ = h_ = 0;
    pending_ = false;
}

SDL_GPURenderPass* OutlinePass::beginMask(SDL_GPUCommandBuffer* cmd, u32 w, u32 h) {
    if (!pipeline_ || w == 0 || h == 0) return nullptr;
    if (!mask_ || w != w_ || h != h_) { // Fenstergroesse geaendert (oder erster Gebrauch)
        if (mask_) SDL_ReleaseGPUTexture(dev_, mask_);
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = kMaskFormat;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        mask_ = SDL_CreateGPUTexture(dev_, &info);
        w_ = mask_ ? w : 0;
        h_ = mask_ ? h : 0;
        if (!mask_) {
            log::error("outline mask {}x{} nicht anlegbar: {}", w, h, SDL_GetError());
            return nullptr;
        }
    }
    SDL_GPUColorTargetInfo color{};
    color.texture = mask_;
    color.clear_color = SDL_FColor{0.f, 0.f, 0.f, 0.f};
    color.load_op = SDL_GPU_LOADOP_CLEAR;
    color.store_op = SDL_GPU_STOREOP_STORE;
    color.cycle = true;
    return SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
}

void OutlinePass::endMask(SDL_GPURenderPass* pass) {
    SDL_EndGPURenderPass(pass);
    pending_ = true;
}

void OutlinePass::composite(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 color, f32 radiusPx) {
    if (!pending_ || !mask_ || !pipeline_) return;
    pending_ = false;
    Uniforms u{};
    u.color[0] = static_cast<f32>(color & 0xFF) / 255.f;
    u.color[1] = static_cast<f32>((color >> 8) & 0xFF) / 255.f;
    u.color[2] = static_cast<f32>((color >> 16) & 0xFF) / 255.f;
    u.color[3] = static_cast<f32>(color >> 24) / 255.f;
    u.texel[0] = 1.f / static_cast<f32>(w_);
    u.texel[1] = 1.f / static_cast<f32>(h_);
    u.radius = radiusPx;
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
    const SDL_GPUTextureSamplerBinding tsb{mask_, sampler_};
    SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
}

} // namespace neuland::gfx
