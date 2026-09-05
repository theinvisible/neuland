#include "gfx/sprite_batch.h"

#include "core/log.h"
#include "gfx/shader.h"

#include <algorithm>
#include <chrono>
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
    pipelines_[0] = makePipeline(vs, fs, target);
    SDL_ReleaseGPUShader(dev, fs);
    if (!pipelines_[0]) {
        SDL_ReleaseGPUShader(dev, vs);
        log::error("sprite pipeline failed: {}", SDL_GetError());
        return false;
    }
    // Wasser-Pipeline (M9): optional — fehlt der Shader, bleibt Wasser statisch (Flags werden maskiert)
    if (SDL_GPUShader* wfs = loadShader(dev, "water.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1)) {
        pipelines_[1] = makePipeline(vs, wfs, target);
        SDL_ReleaseGPUShader(dev, wfs);
    }
    // Auswahl-Kontur (Devlog 038): ebenfalls optional — fehlt sie, zeigt die Auswahl nur die Grundriss-Rauten.
    if (SDL_GPUShader* ofs = loadShader(dev, "outline.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1)) {
        pipelines_[2] = makePipeline(vs, ofs, target);
        SDL_ReleaseGPUShader(dev, ofs);
    }
    SDL_ReleaseGPUShader(dev, vs);
    if (pipelines_[1]) flagMask_ |= kFlagWater; // |=, sonst loescht die zweite Pipeline das Bit der ersten
    else log::warn("water shader fehlt oder baut nicht — Wasser statisch");
    if (pipelines_[2]) flagMask_ |= kFlagOutline;
    else log::warn("outline shader fehlt oder baut nicht — Auswahl ohne Kontur");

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
    log::info("sprite batch: capacity {} ({} KB), Wasser-Pipeline {}, Kontur-Pipeline {}", capacity, binfo.size / 1024,
              pipelines_[1] ? "ja" : "nein", pipelines_[2] ? "ja" : "nein");
    return true;
}

SDL_GPUGraphicsPipeline* SpriteBatch::makePipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, SDL_GPUTextureFormat target) {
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
    return SDL_CreateGPUGraphicsPipeline(dev_, &info);
}

void SpriteBatch::shutdown() {
    if (!dev_) return;
    if (sampler_) SDL_ReleaseGPUSampler(dev_, sampler_);
    if (tbo_) SDL_ReleaseGPUTransferBuffer(dev_, tbo_);
    if (vbo_) SDL_ReleaseGPUBuffer(dev_, vbo_);
    for (SDL_GPUGraphicsPipeline*& p : pipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p);
        p = nullptr;
    }
    sampler_ = nullptr;
    tbo_ = nullptr;
    vbo_ = nullptr;
    dev_ = nullptr;
}

void SpriteBatch::begin() {
    sprites_.clear();
    runs_.clear();
    dropped_ = 0;
    clips_.assign(1, IRect{});
    clipStack_.assign(1, 0u);
}

void SpriteBatch::pushClip(IRect r) {
    const u32 cur = clipStack_.back();
    if (cur != 0) { // Schnitt mit dem aktuellen Clip
        const IRect& c = clips_[cur];
        const i32 x0 = std::max(r.x, c.x), y0 = std::max(r.y, c.y);
        const i32 x1 = std::min(r.right(), c.right()), y1 = std::min(r.bottom(), c.bottom());
        r = {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
    }
    clips_.push_back(r);
    clipStack_.push_back(static_cast<u32>(clips_.size() - 1));
}

void SpriteBatch::popClip() {
    if (clipStack_.size() > 1) clipStack_.pop_back();
}

void SpriteBatch::draw(const SpriteRegion& r, f32 x, f32 y, u32 color, f32 depth, u32 flags) {
    drawRect(r, x, y, static_cast<f32>(r.w), static_cast<f32>(r.h), color, depth, flags);
}

void SpriteBatch::drawRect(const SpriteRegion& r, f32 x, f32 y, f32 w, f32 h, u32 color, f32 depth, u32 flags) {
    if (!r.valid()) return;
    const u32 clip = clipStack_.back();
    if (clip != 0) { // komplett ausserhalb des Clips -> weg
        const IRect& c = clips_[clip];
        if (c.w <= 0 || c.h <= 0 || x >= static_cast<f32>(c.right()) || y >= static_cast<f32>(c.bottom()) || x + w <= static_cast<f32>(c.x) ||
            y + h <= static_cast<f32>(c.y))
            return;
    }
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
    s.clip = clip;
    s.flags = flags & flagMask_; // Pipeline-Flags nur, wenn es die Pipeline gibt (sonst Sprite-Pipeline)
    sprites_.push_back(s);
}

void SpriteBatch::upload(SDL_GPUCommandBuffer* cmd) {
    runs_.clear();
    sortMs_ = 0.0;
    if (sprites_.empty()) return;

    const auto tSort0 = std::chrono::steady_clock::now();
    std::stable_sort(sprites_.begin(), sprites_.end(), [](const SpriteInstance& a, const SpriteInstance& b) {
        return a.depth < b.depth;
    });
    sortMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - tSort0).count();
    for (u32 i = 0; i < sprites_.size(); ++i) {
        if (runs_.empty() || runs_.back().texture != sprites_[i].texture || runs_.back().clip != sprites_[i].clip ||
            runs_.back().flags != sprites_[i].flags)
            runs_.push_back({sprites_[i].texture, sprites_[i].clip, sprites_[i].flags, i, 1});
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

void SpriteBatch::render(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 viewportW, u32 viewportH, const WaterParams& water,
                         const OutlineParams& outline) {
    if (runs_.empty()) return;
    SDL_GPUBufferBinding vb{vbo_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    const Uniforms u{{static_cast<f32>(viewportW), static_cast<f32>(viewportH)}, {0, 0}};
    const SDL_Rect full{0, 0, static_cast<int>(viewportW), static_cast<int>(viewportH)};
    u32 curClip = 0, curFlags = ~0u;
    bool anyClip = false;
    for (const Run& run : runs_) {
        if (run.flags != curFlags) { // Pipeline-Wechsel: Uniforms neu pushen
            curFlags = run.flags;
            SDL_BindGPUGraphicsPipeline(pass, pipelines_[pipeIndex(curFlags)]);
            SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof u);
            // Wasser und Kontur teilen sich Fragment-Slot 0 mit verschiedenen Nutzlasten. Weil jeder Wechsel neu
            // pusht, ist jede Reihenfolge sicher — auch ein Ruecksprung auf Wasser.
            if (curFlags & kFlagOutline) SDL_PushGPUFragmentUniformData(cmd, 0, &outline, sizeof outline);
            else if (curFlags & kFlagWater) SDL_PushGPUFragmentUniformData(cmd, 0, &water, sizeof water);
        }
        if (run.clip != curClip) {
            curClip = run.clip;
            anyClip = true;
            if (curClip == 0) {
                SDL_SetGPUScissor(pass, &full);
            } else {
                const IRect& c = clips_[curClip];
                // in den Viewport klemmen (Scissor ausserhalb ist ungueltig)
                const int x0 = std::clamp(c.x, 0, full.w), y0 = std::clamp(c.y, 0, full.h);
                const int x1 = std::clamp(c.right(), 0, full.w), y1 = std::clamp(c.bottom(), 0, full.h);
                const SDL_Rect sc{x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
                if (sc.w == 0 || sc.h == 0) continue; // nichts sichtbar
                SDL_SetGPUScissor(pass, &sc);
            }
        }
        SDL_GPUTextureSamplerBinding tsb{run.texture, sampler_};
        SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        SDL_DrawGPUPrimitives(pass, 6, run.count, 0, run.first);
    }
    if (anyClip) SDL_SetGPUScissor(pass, &full); // ImGui zeichnet danach im selben Pass
}

} // namespace anno::gfx
