#include "gfx/icon_atlas.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>

namespace neuland::gfx {

bool IconAtlas::init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples) {
    dev_ = dev;
    color_ = color;
    depth_ = depth;
    samples_ = samples;
    return dev_ != nullptr;
}

void IconAtlas::release() {
    if (!dev_) return;
    if (tex_) SDL_ReleaseGPUTexture(dev_, tex_);
    if (msaa_) SDL_ReleaseGPUTexture(dev_, msaa_);
    if (depthTex_) SDL_ReleaseGPUTexture(dev_, depthTex_);
    tex_ = msaa_ = depthTex_ = nullptr;
    cells_ = rows_ = 0;
    drawn_ = false;
}

void IconAtlas::shutdown() {
    release();
    dev_ = nullptr;
}

bool IconAtlas::resize(u32 cells) {
    const u32 rows = std::max(1u, (cells + kCols - 1) / kCols);
    if (tex_ && rows == rows_) { // gleiche Textur, neues Bild
        cells_ = cells;
        return true;
    }
    release();
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.width = kCols * kCellPx;
    info.height = rows * kCellPx;
    info.layer_count_or_depth = 1;
    info.format = color_;
    info.num_levels = kMipLevels;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tex_ = SDL_CreateGPUTexture(dev_, &info);
    info.num_levels = 1;
    info.sample_count = samples_;
    if (samples_ != SDL_GPU_SAMPLECOUNT_1) {
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        msaa_ = SDL_CreateGPUTexture(dev_, &info);
    }
    info.format = depth_;
    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depthTex_ = SDL_CreateGPUTexture(dev_, &info);
    if (!tex_ || !depthTex_ || (samples_ != SDL_GPU_SAMPLECOUNT_1 && !msaa_)) {
        log::error("icon atlas {}x{} nicht anlegbar: {}", kCols * kCellPx, rows * kCellPx, SDL_GetError());
        release();
        return false;
    }
    cells_ = cells;
    rows_ = rows;
    return true;
}

SpriteRegion IconAtlas::region(u32 cell) const {
    SpriteRegion r;
    if (!tex_ || !drawn_ || cell >= cells_) return r;
    const f32 w = static_cast<f32>(kCols * kCellPx), h = static_cast<f32>(rows_ * kCellPx);
    r.texture = tex_;
    r.x = (cell % kCols) * kCellPx;
    r.y = (cell / kCols) * kCellPx;
    r.w = r.h = kCellPx;
    r.u0 = static_cast<f32>(r.x) / w;
    r.v0 = static_cast<f32>(r.y) / h;
    r.u1 = static_cast<f32>(r.x + kCellPx) / w;
    r.v1 = static_cast<f32>(r.y + kCellPx) / h;
    return r;
}

SDL_GPURenderPass* IconAtlas::begin(SDL_GPUCommandBuffer* cmd) {
    if (!tex_) return nullptr;
    SDL_GPUColorTargetInfo color{};
    color.clear_color = SDL_FColor{0.f, 0.f, 0.f, 0.f};
    color.load_op = SDL_GPU_LOADOP_CLEAR;
    if (msaa_) {
        color.texture = msaa_;
        color.resolve_texture = tex_;
        color.store_op = SDL_GPU_STOREOP_RESOLVE;
        color.cycle = true;
    } else {
        color.texture = tex_;
        color.store_op = SDL_GPU_STOREOP_STORE;
    }
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = depthTex_;
    depth.clear_depth = 1.f;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.cycle = true;
    return SDL_BeginGPURenderPass(cmd, &color, 1, &depth);
}

void IconAtlas::setCell(SDL_GPURenderPass* pass, u32 cell) {
    const f32 x = static_cast<f32>((cell % kCols) * kCellPx), y = static_cast<f32>((cell / kCols) * kCellPx);
    const SDL_GPUViewport vp{x, y, static_cast<f32>(kCellPx), static_cast<f32>(kCellPx), 0.f, 1.f};
    const SDL_Rect sc{static_cast<int>(x), static_cast<int>(y), static_cast<int>(kCellPx), static_cast<int>(kCellPx)};
    SDL_SetGPUViewport(pass, &vp);
    SDL_SetGPUScissor(pass, &sc);
}

void IconAtlas::end(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass) {
    SDL_EndGPURenderPass(pass);
    SDL_GenerateMipmapsForGPUTexture(cmd, tex_); // kleine Icons (Top-Bar) lesen eine passende Stufe statt zu flimmern
    drawn_ = true;
}

Mat4 iconViewProj(Vec3 lo, Vec3 hi, Vec3& eye) {
    // Blickrichtung wie die 2D-Ansicht: 45 Grad gedreht, 30 Grad ueber dem Horizont (Dimetrie der Iso-Kacheln).
    const f32 pitch = radians(30.f), a = radians(45.f);
    const Vec3 f{-std::cos(a) * std::cos(pitch), -std::sin(pitch), -std::sin(a) * std::cos(pitch)};
    const Vec3 s = normalize(cross(f, Vec3{0, 1, 0}));
    const Vec3 u = cross(s, f);
    // Ausdehnung des Quaders entlang der drei Kameraachsen aus seinen acht Ecken.
    f32 s0 = 1e9f, s1 = -1e9f, u0 = 1e9f, u1 = -1e9f, f0 = 1e9f, f1 = -1e9f;
    for (int k = 0; k < 8; ++k) {
        const Vec3 p{(k & 1) ? hi.x : lo.x, (k & 2) ? hi.y : lo.y, (k & 4) ? hi.z : lo.z};
        s0 = std::min(s0, dot(p, s)); s1 = std::max(s1, dot(p, s));
        u0 = std::min(u0, dot(p, u)); u1 = std::max(u1, dot(p, u));
        f0 = std::min(f0, dot(p, f)); f1 = std::max(f1, dot(p, f));
    }
    // Quadratischer Ausschnitt um die Mitte, mit etwas Rand; die Zelle ist quadratisch.
    const f32 half = std::max(0.05f, std::max(s1 - s0, u1 - u0) * 0.5f * 1.06f);
    const f32 cs = (s0 + s1) * 0.5f, cu = (u0 + u1) * 0.5f;
    const f32 depth = (f1 - f0) + 2.f;
    eye = s * cs + u * cu + f * (f0 - 1.f); // einen Schritt vor der vordersten Ecke
    const Mat4 view = viewFromBasis(s, u, f, eye);
    return mul(orthographic(-half, half, -half, half, 0.f, depth), view);
}

} // namespace neuland::gfx
