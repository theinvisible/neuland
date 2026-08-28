#include "gfx/sprite_batch.h"

#include "core/log.h"
#include "gfx/shader.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace anno::gfx {

namespace {
struct Uniforms {
    f32 viewport[2];
    f32 pad[2];
};
} // namespace

bool SpriteBatch::init(SDL_GPUDevice* dev, SDL_GPUTextureFormat target, u32 capacity) {
    dev_ = dev;
    capacity_ = capacity;

    SDL_GPUShader* vs = loadShader(dev, "sprite.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* fs = loadShader(dev, "sprite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0);
    if (!vs || !fs) return false;

    SDL_GPUVertexBufferDescription vbDesc{};
    vbDesc.slot = 0;
    vbDesc.pitch = sizeof(SpriteInstance);
    vbDesc.input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;

    SDL_GPUVertexAttribute attrs[3]{};
    attrs[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(SpriteInstance, x)};
    attrs[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(SpriteInstance, u0)};
    attrs[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SpriteInstance, color)};

    SDL_GPUColorTargetDescription colorTarget{};
    colorTarget.format = target;
    // Premultiplied Alpha
    colorTarget.blend_state.enable_blend = true;
    colorTarget.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    colorTarget.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colorTarget.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    colorTarget.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    colorTarget.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colorTarget.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = fs;
    info.vertex_input_state.vertex_buffer_descriptions = &vbDesc;
    info.vertex_input_state.num_vertex_buffers = 1;
    info.vertex_input_state.vertex_attributes = attrs;
    info.vertex_input_state.num_vertex_attributes = 3;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.target_info.color_target_descriptions = &colorTarget;
    info.target_info.num_color_targets = 1;

    pipeline_ = SDL_CreateGPUGraphicsPipeline(dev, &info);
    SDL_ReleaseGPUShader(dev, vs);
    SDL_ReleaseGPUShader(dev, fs);
    if (!pipeline_) {
        log::error("sprite pipeline failed: {}", SDL_GetError());
        return false;
    }

    SDL_GPUBufferCreateInfo binfo{};
    binfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    binfo.size = capacity * sizeof(SpriteInstance);
    vbo_ = SDL_CreateGPUBuffer(dev, &binfo);
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = binfo.size;
    tbo_ = SDL_CreateGPUTransferBuffer(dev, &tinfo);
    if (!vbo_ || !tbo_) {
        log::error("sprite buffers failed: {}", SDL_GetError());
        return false;
    }

    SDL_GPUSamplerCreateInfo sinfo{};
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = SDL_CreateGPUSampler(dev, &sinfo);
    if (!sampler_) {
        log::error("sampler failed: {}", SDL_GetError());
        return false;
    }

    sprites_.reserve(capacity);
    log::info("sprite batch: capacity {} ({} KB)", capacity, binfo.size / 1024);
    return true;
}

void SpriteBatch::shutdown() {
    if (!dev_) return;
    if (sampler_) SDL_ReleaseGPUSampler(dev_, sampler_);
    if (tbo_) SDL_ReleaseGPUTransferBuffer(dev_, tbo_);
    if (vbo_) SDL_ReleaseGPUBuffer(dev_, vbo_);
    if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(dev_, pipeline_);
    sampler_ = nullptr;
    tbo_ = nullptr;
    vbo_ = nullptr;
    pipeline_ = nullptr;
    dev_ = nullptr;
}

void SpriteBatch::begin() {
    sprites_.clear();
    runs_.clear();
    dropped_ = 0;
}

void SpriteBatch::draw(const SpriteRegion& r, f32 x, f32 y, u32 color, f32 depth) {
    drawRect(r, x, y, static_cast<f32>(r.w), static_cast<f32>(r.h), color, depth);
}

void SpriteBatch::drawRect(const SpriteRegion& r, f32 x, f32 y, f32 w, f32 h, u32 color, f32 depth) {
    if (!r.valid()) return;
    if (sprites_.size() >= capacity_) {
        ++dropped_;
        return;
    }
    SpriteInstance s;
    s.x = std::round(x);
    s.y = std::round(y);
    s.w = w;
    s.h = h;
    s.u0 = r.u0;
    s.v0 = r.v0;
    s.u1 = r.u1;
    s.v1 = r.v1;
    s.color = color;
    s.depth = depth;
    s.texture = r.texture;
    sprites_.push_back(s);
}

void SpriteBatch::upload(SDL_GPUCommandBuffer* cmd) {
    runs_.clear();
    if (sprites_.empty()) return;

    std::stable_sort(sprites_.begin(), sprites_.end(), [](const SpriteInstance& a, const SpriteInstance& b) {
        return a.depth < b.depth;
    });
    for (u32 i = 0; i < sprites_.size(); ++i) {
        if (runs_.empty() || runs_.back().texture != sprites_[i].texture)
            runs_.push_back({sprites_[i].texture, i, 1});
        else
            ++runs_.back().count;
    }

    const u32 bytes = static_cast<u32>(sprites_.size() * sizeof(SpriteInstance));
    void* dst = SDL_MapGPUTransferBuffer(dev_, tbo_, true);
    std::memcpy(dst, sprites_.data(), bytes);
    SDL_UnmapGPUTransferBuffer(dev_, tbo_);

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation src{tbo_, 0};
    SDL_GPUBufferRegion dstRegion{vbo_, 0, bytes};
    SDL_UploadToGPUBuffer(copy, &src, &dstRegion, true);
    SDL_EndGPUCopyPass(copy);
}

void SpriteBatch::render(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 viewportW, u32 viewportH) {
    if (runs_.empty()) return;
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_GPUBufferBinding vb{vbo_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    const Uniforms u{{static_cast<f32>(viewportW), static_cast<f32>(viewportH)}, {0, 0}};
    SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof u);
    for (const Run& run : runs_) {
        SDL_GPUTextureSamplerBinding tsb{run.texture, sampler_};
        SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        SDL_DrawGPUPrimitives(pass, 6, run.count, 0, run.first);
    }
}

} // namespace anno::gfx
