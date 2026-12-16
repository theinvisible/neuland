#include "gfx/mesh_renderer.h"

#include "core/log.h"
#include "gfx/shader.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace neuland::gfx {

namespace {
// cbuffer Light in shaders/scene.hlsli — Feld fuer Feld dasselbe, jede Zeile 16 Byte.
struct FragUniforms {
    f32 camPos[3];
    f32 time;
    f32 sunDir[3];
    f32 fogStart;
    f32 fogColor[3];
    f32 fogEnd;
    f32 waterDeep[3];
    f32 waterY;
    f32 sunColor[3];
    f32 shadowStrength;
    f32 skyColor[3];
    f32 shadowTexel;
    f32 groundColor[3];
    f32 shadowOffset;
    f32 shadowFadeStart, shadowFadeEnd, shadowBias, detailOn;
    f32 shadowViewProj[16];
    f32 layerInfo[32][4];
};
static_assert(sizeof(FragUniforms) == 704);
constexpr u32 kMaxLayers = 32; // layerInfo in scene.hlsli
static_assert(data::kMaxMaterials + 1 <= kMaxLayers);

void put3(f32 dst[3], Vec3 v) {
    dst[0] = v.x;
    dst[1] = v.y;
    dst[2] = v.z;
}

// cbuffer Scene of mesh.vert (model.vert reads only the matrix)
void pushSceneUniforms(SDL_GPUCommandBuffer* cmd, const Mat4& viewProj, f32 time) {
    f32 u[20] = {};
    static_assert(sizeof viewProj.m == 16 * sizeof(f32));
    std::memcpy(u, viewProj.m, sizeof viewProj.m);
    u[16] = time;
    SDL_PushGPUVertexUniformData(cmd, 0, u, sizeof u);
}
} // namespace

bool MeshRenderer::init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples,
                        SDL_GPUTextureFormat mask, u32 shadowSize) {
    dev_ = dev;
    color_ = color;
    depth_ = depth;
    samples_ = samples;
    if (!initShadowMap(shadowSize)) return false; // vor den Pipelines: sie brauchen das Format der Karte
    if (!createScenePipelines()) return false;
    // Kontur-Maske und Schattenkarte: eigene Ziele, von der Kantenglaettung der Szene unabhaengig.
    SDL_GPUShader* vs = loadShader(dev, "mesh.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* mvs = loadShader(dev, "model.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* kfs = loadShader(dev, "mask.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader* dfs = loadShader(dev, "depth.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    if (vs && mvs && kfs && dfs) {
        const SDL_GPUTextureFormat none = SDL_GPU_TEXTUREFORMAT_INVALID;
        maskPipeline_ = makePipeline(mvs, kfs, false, false, true, Target{mask, SDL_GPU_SAMPLECOUNT_1, none});
        const Target shadow{none, SDL_GPU_SAMPLECOUNT_1, shadowFormat_, true};
        shadowPipelines_[0] = makePipeline(vs, dfs, false, true, false, shadow);
        shadowPipelines_[1] = makePipeline(mvs, dfs, false, true, true, shadow);
    }
    for (SDL_GPUShader* sh : {vs, mvs, kfs, dfs})
        if (sh) SDL_ReleaseGPUShader(dev, sh);
    if (!maskPipeline_ || !shadowPipelines_[0] || !shadowPipelines_[1]) {
        log::error("mesh pipelines failed: {}", SDL_GetError());
        return false;
    }
    // Texturschichten: wiederholend, mit Verkleinerungsstufen und anisotrop — der Boden liegt meist flach im Bild.
    SDL_GPUSamplerCreateInfo sinfo{};
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.enable_anisotropy = true;
    sinfo.max_anisotropy = 8.f;
    sinfo.max_lod = 1000.f;
    matSampler_ = SDL_CreateGPUSampler(dev, &sinfo);
    if (!matSampler_) {
        log::error("material sampler failed: {}", SDL_GetError());
        return false;
    }
    if (!growInstances(64u * 1024u) || !growDynamic(256u * 1024u, 256u * 1024u)) return false;
    // Neutrale Texturschichten, damit vom ersten Pass an etwas gebunden ist; die echten kommen mit den Modellen.
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(dev);
    if (!cmd) return false;
    beginUploads(cmd);
    setMaterials(buildMaterialAtlas({}, 4));
    endUploads();
    SDL_SubmitGPUCommandBuffer(cmd);
    return matTex_ != nullptr;
}

// Die fuenf Pipelines des Szene-Passes. Sie haengen an der Sample-Zahl — wechselt die Kantenglaettung, entstehen
// sie hier neu (setSamples); alles andere am Renderer bleibt.
bool MeshRenderer::createScenePipelines() {
    for (SDL_GPUGraphicsPipeline*& p : pipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p); // Freigabe ist verzoegert: laufende Frames behalten sie
        p = nullptr;
    }
    for (SDL_GPUGraphicsPipeline*& p : modelPipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p);
        p = nullptr;
    }
    SDL_GPUShader* vs = loadShader(dev_, "mesh.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* mvs = loadShader(dev_, "model.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* fs = loadShader(dev_, "mesh.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1);    // Schattenkarte + Texturschichten
    SDL_GPUShader* wfs = loadShader(dev_, "water3d.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1); // nur die Schattenkarte
    if (vs && mvs && fs && wfs) {
        const Target scene{color_, samples_, depth_};
        pipelines_[Opaque] = makePipeline(vs, fs, false, true, false, scene);
        pipelines_[Water] = makePipeline(vs, wfs, true, false, false, scene);
        pipelines_[Alpha] = makePipeline(vs, fs, true, false, false, scene);
        modelPipelines_[0] = makePipeline(mvs, fs, false, true, true, scene);
        modelPipelines_[1] = makePipeline(mvs, fs, true, false, true, scene);
    }
    for (SDL_GPUShader* sh : {vs, mvs, fs, wfs})
        if (sh) SDL_ReleaseGPUShader(dev_, sh);
    if (!pipelines_[Opaque] || !pipelines_[Water] || !pipelines_[Alpha] || !modelPipelines_[0] || !modelPipelines_[1]) {
        log::error("mesh pipelines failed: {}", SDL_GetError());
        return false;
    }
    return true;
}

bool MeshRenderer::setSamples(SDL_GPUSampleCount samples) {
    if (!dev_) return false;
    if (samples == samples_) return true;
    samples_ = samples;
    bound_ = nullptr;
    return createScenePipelines();
}

bool MeshRenderer::setShadowSize(u32 size) {
    if (!dev_) return false;
    const u32 want = size > 0 ? std::clamp(size, 256u, 8192u) : 0u;
    if (want == shadowSize()) return true;
    return initShadowMap(size); // gleiches Format wie zuvor: die Tiefen-Pipelines bleiben gueltig
}

// Schattenkarte: eine Tiefentextur, die sich auch lesen laesst, und ein Sampler, der beim Lesen gleich vergleicht
// (und dabei vier Texel mittelt). Ohne Schatten bleibt sie winzig — gebunden sein muss sie trotzdem.
bool MeshRenderer::initShadowMap(u32 size) {
    if (shadowTex_) SDL_ReleaseGPUTexture(dev_, shadowTex_); // erneuter Aufruf (setShadowSize): Freigabe ist verzoegert
    if (shadowSampler_) SDL_ReleaseGPUSampler(dev_, shadowSampler_);
    shadowTex_ = nullptr;
    shadowSampler_ = nullptr;
    shadowOn_ = size > 0;
    shadowSize_ = shadowOn_ ? std::clamp(size, 256u, 8192u) : 16u;
    shadowFormat_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    // 16 Bit reichen: die Tiefe der Karte ist linear (Parallelprojektion) und umfasst einige Dutzend bis wenige
    // hundert Tiles. Das halbiert den Speicher der Karte gegenueber 32 Bit (4096 px: 32 statt 64 MB).
    for (const SDL_GPUTextureFormat fmt : {SDL_GPU_TEXTUREFORMAT_D16_UNORM, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREFORMAT_D24_UNORM})
        if (SDL_GPUTextureSupportsFormat(dev_, fmt, SDL_GPU_TEXTURETYPE_2D, usage)) {
            shadowFormat_ = fmt;
            break;
        }
    if (shadowFormat_ == SDL_GPU_TEXTUREFORMAT_INVALID) {
        log::error("kein lesbares Tiefenformat fuer die Schattenkarte");
        return false;
    }
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = shadowFormat_;
    info.width = info.height = shadowSize_;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.usage = usage;
    shadowTex_ = SDL_CreateGPUTexture(dev_, &info);
    SDL_GPUSamplerCreateInfo sinfo{};
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sinfo.enable_compare = true;
    sinfo.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL; // 1, wo der Messpunkt nicht hinter dem Eintrag der Karte liegt
    shadowSampler_ = SDL_CreateGPUSampler(dev_, &sinfo);
    if (!shadowTex_ || !shadowSampler_) {
        log::error("Schattenkarte {}x{} nicht anlegbar: {}", shadowSize_, shadowSize_, SDL_GetError());
        return false;
    }
    log::info("3D-Szene: Schattenkarte {}x{} (Format {}){}", shadowSize_, shadowSize_, static_cast<int>(shadowFormat_), shadowOn_ ? "" : " — Schatten aus");
    return true;
}

SDL_GPUGraphicsPipeline* MeshRenderer::makePipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, bool blend, bool depthWrite, bool instanced,
                                                    Target target) {
    SDL_GPUVertexBufferDescription vbDesc[2]{};
    vbDesc[0].slot = 0;
    vbDesc[0].pitch = sizeof(MeshVertex);
    vbDesc[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    vbDesc[1].slot = 1; // nur instanziert: gfx::ModelInstance
    vbDesc[1].pitch = sizeof(ModelInstance);
    vbDesc[1].input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;

    SDL_GPUVertexAttribute attrs[8]{};
    attrs[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(MeshVertex, x)};
    attrs[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeshVertex, color)};
    attrs[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeshVertex, mat)};
    attrs[3] = {3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m)};
    attrs[4] = {4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m) + 16};
    attrs[5] = {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m) + 32};
    attrs[6] = {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ModelInstance, tint)};
    attrs[7] = {7, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ModelInstance, party)};

    const bool hasColor = target.format != SDL_GPU_TEXTUREFORMAT_INVALID, hasDepth = target.depth != SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUColorTargetDescription colorTarget{};
    colorTarget.format = target.format;
    if (blend) { // Vertexfarben sind nicht vormultipliziert
        colorTarget.blend_state.enable_blend = true;
        colorTarget.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        colorTarget.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        colorTarget.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        colorTarget.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        colorTarget.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        colorTarget.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = fs;
    info.vertex_input_state.vertex_buffer_descriptions = vbDesc;
    info.vertex_input_state.num_vertex_buffers = instanced ? 2 : 1;
    info.vertex_input_state.vertex_attributes = attrs;
    info.vertex_input_state.num_vertex_attributes = instanced ? 8 : 3;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    // Kein Culling: der Shader dreht die Normale zum Betrachter, die Umlaufrichtung ist damit frei (mesh_builder.h).
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    if (target.depthBias) {
        // Schattenkarte: je schraeger eine Flaeche zur Sonne steht, desto weiter rueckt ihre Tiefe nach hinten —
        // sonst beschattet sie sich selbst in Streifen. Den Rest tut der Versatz im Shader (shadow.hlsli).
        info.rasterizer_state.enable_depth_bias = true;
        info.rasterizer_state.depth_bias_slope_factor = 1.5f;
    }
    info.multisample_state.sample_count = target.samples;
    info.depth_stencil_state.enable_depth_test = hasDepth;
    info.depth_stencil_state.enable_depth_write = hasDepth && depthWrite;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    info.target_info.color_target_descriptions = hasColor ? &colorTarget : nullptr;
    info.target_info.num_color_targets = hasColor ? 1 : 0;
    info.target_info.has_depth_stencil_target = hasDepth;
    if (hasDepth) info.target_info.depth_stencil_format = target.depth;
    return SDL_CreateGPUGraphicsPipeline(dev_, &info);
}

void MeshRenderer::shutdown() {
    if (!dev_) return;
    if (dynTbo_) SDL_ReleaseGPUTransferBuffer(dev_, dynTbo_);
    if (dynVbo_) SDL_ReleaseGPUBuffer(dev_, dynVbo_);
    if (dynIbo_) SDL_ReleaseGPUBuffer(dev_, dynIbo_);
    if (instTbo_) SDL_ReleaseGPUTransferBuffer(dev_, instTbo_);
    if (instVbo_) SDL_ReleaseGPUBuffer(dev_, instVbo_);
    instTbo_ = nullptr;
    instVbo_ = nullptr;
    instCap_ = 0;
    for (SDL_GPUGraphicsPipeline*& p : pipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p);
        p = nullptr;
    }
    for (SDL_GPUGraphicsPipeline*& p : modelPipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p);
        p = nullptr;
    }
    if (maskPipeline_) SDL_ReleaseGPUGraphicsPipeline(dev_, maskPipeline_);
    maskPipeline_ = nullptr;
    for (SDL_GPUGraphicsPipeline*& p : shadowPipelines_) {
        if (p) SDL_ReleaseGPUGraphicsPipeline(dev_, p);
        p = nullptr;
    }
    if (shadowTex_) SDL_ReleaseGPUTexture(dev_, shadowTex_);
    if (shadowSampler_) SDL_ReleaseGPUSampler(dev_, shadowSampler_);
    if (matTex_) SDL_ReleaseGPUTexture(dev_, matTex_);
    if (matSampler_) SDL_ReleaseGPUSampler(dev_, matSampler_);
    shadowTex_ = matTex_ = nullptr;
    shadowSampler_ = matSampler_ = nullptr;
    shadowOn_ = false;
    dynTbo_ = nullptr;
    dynVbo_ = nullptr;
    dynIbo_ = nullptr;
    dynVertCap_ = dynIndexCap_ = 0;
    dev_ = nullptr;
}

// Dynamische Puffer mindestens so gross machen; waechst in Verdopplungen und schrumpft nie.
bool MeshRenderer::growDynamic(u32 vertBytes, u32 indexBytes) {
    if (vertBytes <= dynVertCap_ && indexBytes <= dynIndexCap_ && dynVbo_) return true;
    u32 vcap = std::max(dynVertCap_, 64u * 1024u), icap = std::max(dynIndexCap_, 64u * 1024u);
    while (vcap < vertBytes) vcap *= 2;
    while (icap < indexBytes) icap *= 2;
    if (dynTbo_) SDL_ReleaseGPUTransferBuffer(dev_, dynTbo_);
    if (dynVbo_) SDL_ReleaseGPUBuffer(dev_, dynVbo_);
    if (dynIbo_) SDL_ReleaseGPUBuffer(dev_, dynIbo_);
    SDL_GPUBufferCreateInfo vinfo{};
    vinfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    vinfo.size = vcap;
    dynVbo_ = SDL_CreateGPUBuffer(dev_, &vinfo);
    SDL_GPUBufferCreateInfo iinfo{};
    iinfo.usage = SDL_GPU_BUFFERUSAGE_INDEX;
    iinfo.size = icap;
    dynIbo_ = SDL_CreateGPUBuffer(dev_, &iinfo);
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = vcap + icap;
    dynTbo_ = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    if (!dynVbo_ || !dynIbo_ || !dynTbo_) {
        log::error("mesh buffers ({} + {} KB) failed: {}", vcap / 1024, icap / 1024, SDL_GetError());
        dynVertCap_ = dynIndexCap_ = 0;
        return false;
    }
    dynVertCap_ = vcap;
    dynIndexCap_ = icap;
    return true;
}

bool MeshRenderer::growInstances(u32 bytes) {
    if (bytes <= instCap_ && instVbo_) return true;
    u32 cap = std::max(instCap_, 16u * 1024u);
    while (cap < bytes) cap *= 2;
    if (instTbo_) SDL_ReleaseGPUTransferBuffer(dev_, instTbo_);
    if (instVbo_) SDL_ReleaseGPUBuffer(dev_, instVbo_);
    SDL_GPUBufferCreateInfo vinfo{};
    vinfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    vinfo.size = cap;
    instVbo_ = SDL_CreateGPUBuffer(dev_, &vinfo);
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = cap;
    instTbo_ = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    if (!instVbo_ || !instTbo_) {
        log::error("instance buffer ({} KB) failed: {}", cap / 1024, SDL_GetError());
        instCap_ = 0;
        return false;
    }
    instCap_ = cap;
    return true;
}

void MeshRenderer::setInstances(std::span<const ModelInstance> instances) {
    instCount_ = 0;
    const u32 bytes = static_cast<u32>(instances.size_bytes());
    if (bytes == 0 || !copy_ || !growInstances(bytes)) return;
    void* dst = SDL_MapGPUTransferBuffer(dev_, instTbo_, true);
    std::memcpy(dst, instances.data(), bytes);
    SDL_UnmapGPUTransferBuffer(dev_, instTbo_);
    const SDL_GPUTransferBufferLocation src{instTbo_, 0};
    const SDL_GPUBufferRegion region{instVbo_, 0, bytes};
    SDL_UploadToGPUBuffer(copy_, &src, &region, true);
    instCount_ = static_cast<u32>(instances.size());
}

// Alle Schichten und Stufen in einem Transfer-Buffer hintereinander, dann je Stufe und Schicht ein Upload.
void MeshRenderer::setMaterials(const MaterialAtlas& a) {
    if (!copy_ || a.size == 0 || a.layers == 0 || a.layers > kMaxLayers || a.mips.empty()) return;
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    info.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    info.width = info.height = a.size;
    info.layer_count_or_depth = a.layers;
    info.num_levels = static_cast<u32>(a.mips.size());
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    u32 total = 0;
    for (const std::vector<u8>& m : a.mips) total += static_cast<u32>(m.size());
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = total;
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(dev_, &info);
    SDL_GPUTransferBuffer* tbo = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    u8* dst = tbo ? static_cast<u8*>(SDL_MapGPUTransferBuffer(dev_, tbo, false)) : nullptr;
    if (!tex || !dst) {
        log::error("Texturschichten {}x{} x {} nicht anlegbar: {}", a.size, a.size, a.layers, SDL_GetError());
        if (tbo) SDL_ReleaseGPUTransferBuffer(dev_, tbo);
        if (tex) SDL_ReleaseGPUTexture(dev_, tex);
        return;
    }
    u32 at = 0;
    for (const std::vector<u8>& m : a.mips) {
        std::memcpy(dst + at, m.data(), m.size());
        at += static_cast<u32>(m.size());
    }
    SDL_UnmapGPUTransferBuffer(dev_, tbo);
    at = 0;
    for (u32 level = 0; level < a.mips.size(); ++level) {
        const u32 w = std::max(1u, a.size >> level);
        for (u32 layer = 0; layer < a.layers; ++layer) {
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = tbo;
            src.offset = at + layer * w * w;
            src.pixels_per_row = w;
            src.rows_per_layer = w;
            SDL_GPUTextureRegion region{};
            region.texture = tex;
            region.mip_level = level;
            region.layer = layer;
            region.w = region.h = w;
            region.d = 1;
            SDL_UploadToGPUTexture(copy_, &src, &region, false);
        }
        at += static_cast<u32>(a.mips[level].size());
    }
    SDL_ReleaseGPUTransferBuffer(dev_, tbo);
    if (matTex_) SDL_ReleaseGPUTexture(dev_, matTex_); // Freigabe ist verzoegert: laufende Frames behalten sie
    matTex_ = tex;
    for (auto& row : layerInfo_) row[0] = row[1] = row[2] = row[3] = 0.f;
    for (u32 i = 0; i < a.layers && i < a.info.size(); ++i) {
        layerInfo_[i][0] = a.info[i].scaleU;
        layerInfo_[i][1] = a.info[i].scaleV;
        layerInfo_[i][2] = a.info[i].strength;
    }
}

void MeshRenderer::beginUploads(SDL_GPUCommandBuffer* cmd) {
    cmd_ = cmd;
    copy_ = SDL_BeginGPUCopyPass(cmd);
    instCount_ = 0;
    drawCalls_ = 0; // zaehlt alle Paesse dieses Frames: Szene, Kontur-Maske und (selten) die Vorschaubilder
    for (const MeshBuilder*& p : pending_) p = nullptr;
}

MeshRenderer::Mesh MeshRenderer::createMesh(const MeshBuilder& b) {
    Mesh m;
    if (b.empty() || !copy_) return m;
    const u32 vbytes = static_cast<u32>(b.verts.size() * sizeof(MeshVertex));
    const u32 ibytes = static_cast<u32>(b.indices.size() * sizeof(u32));
    SDL_GPUBufferCreateInfo vinfo{};
    vinfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    vinfo.size = vbytes;
    SDL_GPUBufferCreateInfo iinfo{};
    iinfo.usage = SDL_GPU_BUFFERUSAGE_INDEX;
    iinfo.size = ibytes;
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = vbytes + ibytes;
    m.vbo = SDL_CreateGPUBuffer(dev_, &vinfo);
    m.ibo = SDL_CreateGPUBuffer(dev_, &iinfo);
    SDL_GPUTransferBuffer* tbo = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    u8* dst = tbo ? static_cast<u8*>(SDL_MapGPUTransferBuffer(dev_, tbo, false)) : nullptr;
    if (!m.vbo || !m.ibo || !dst) {
        log::error("static mesh ({} KB) failed: {}", (vbytes + ibytes) / 1024, SDL_GetError());
        if (tbo) SDL_ReleaseGPUTransferBuffer(dev_, tbo);
        if (m.vbo) SDL_ReleaseGPUBuffer(dev_, m.vbo);
        if (m.ibo) SDL_ReleaseGPUBuffer(dev_, m.ibo);
        return {};
    }
    std::memcpy(dst, b.verts.data(), vbytes);
    std::memcpy(dst + vbytes, b.indices.data(), ibytes);
    SDL_UnmapGPUTransferBuffer(dev_, tbo);
    const SDL_GPUTransferBufferLocation vsrc{tbo, 0}, isrc{tbo, vbytes};
    const SDL_GPUBufferRegion vdst{m.vbo, 0, vbytes}, idst{m.ibo, 0, ibytes};
    SDL_UploadToGPUBuffer(copy_, &vsrc, &vdst, false);
    SDL_UploadToGPUBuffer(copy_, &isrc, &idst, false);
    SDL_ReleaseGPUTransferBuffer(dev_, tbo); // SDL haelt ihn, bis der Command-Buffer durch ist
    m.indexCount = static_cast<u32>(b.indices.size());
    m.bytes = vbytes + ibytes;
    staticBytes_ += m.bytes;
    return m;
}

void MeshRenderer::release(Mesh& m) {
    if (!dev_) return;
    if (m.vbo) SDL_ReleaseGPUBuffer(dev_, m.vbo);
    if (m.ibo) SDL_ReleaseGPUBuffer(dev_, m.ibo);
    staticBytes_ -= std::min<u64>(staticBytes_, m.bytes);
    m = {};
}

void MeshRenderer::setDynamic(Layer layer, const MeshBuilder& b) { pending_[layer] = &b; }

void MeshRenderer::endUploads() {
    u32 nv = 0, ni = 0;
    for (const MeshBuilder* p : pending_)
        if (p) {
            nv += static_cast<u32>(p->verts.size());
            ni += static_cast<u32>(p->indices.size());
        }
    for (Range& r : ranges_) r = {};
    dynVerts_ = nv;
    dynIndices_ = ni;
    const u32 vbytes = nv * static_cast<u32>(sizeof(MeshVertex)), ibytes = ni * static_cast<u32>(sizeof(u32));
    if (ni > 0 && growDynamic(vbytes, ibytes)) {
        // Gemappter Speicher: streng aufsteigend schreiben, nie daraus lesen (wie SpriteBatch::upload).
        u8* dst = static_cast<u8*>(SDL_MapGPUTransferBuffer(dev_, dynTbo_, true));
        u32 vAt = 0, iAt = 0;
        for (int l = 0; l < LayerCount; ++l) {
            const MeshBuilder* p = pending_[l];
            if (!p || p->empty()) continue;
            std::memcpy(dst + vAt * sizeof(MeshVertex), p->verts.data(), p->verts.size() * sizeof(MeshVertex));
            ranges_[l].vertexOffset = static_cast<i32>(vAt);
            vAt += static_cast<u32>(p->verts.size());
        }
        for (int l = 0; l < LayerCount; ++l) {
            const MeshBuilder* p = pending_[l];
            if (!p || p->empty()) continue;
            std::memcpy(dst + vbytes + iAt * sizeof(u32), p->indices.data(), p->indices.size() * sizeof(u32));
            ranges_[l].firstIndex = iAt;
            ranges_[l].indexCount = static_cast<u32>(p->indices.size());
            iAt += static_cast<u32>(p->indices.size());
        }
        SDL_UnmapGPUTransferBuffer(dev_, dynTbo_);
        const SDL_GPUTransferBufferLocation vsrc{dynTbo_, 0}, isrc{dynTbo_, vbytes};
        const SDL_GPUBufferRegion vdst{dynVbo_, 0, vbytes}, idst{dynIbo_, 0, ibytes};
        SDL_UploadToGPUBuffer(copy_, &vsrc, &vdst, true);
        SDL_UploadToGPUBuffer(copy_, &isrc, &idst, true);
    }
    SDL_EndGPUCopyPass(copy_);
    copy_ = nullptr;
    cmd_ = nullptr;
}

void MeshRenderer::begin(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SceneParams& p) {
    cmd_ = cmd;
    pass_ = pass;
    FragUniforms fu{};
    const Vec3 sun = normalize(p.sunDir);
    fu.camPos[0] = p.camPos.x; fu.camPos[1] = p.camPos.y; fu.camPos[2] = p.camPos.z;
    fu.time = p.time;
    fu.sunDir[0] = sun.x; fu.sunDir[1] = sun.y; fu.sunDir[2] = sun.z;
    fu.fogStart = p.fogStart;
    fu.fogColor[0] = p.fogColor.x; fu.fogColor[1] = p.fogColor.y; fu.fogColor[2] = p.fogColor.z;
    fu.fogEnd = p.fogEnd;
    fu.waterDeep[0] = p.waterDeep.x; fu.waterDeep[1] = p.waterDeep.y; fu.waterDeep[2] = p.waterDeep.z;
    fu.waterY = p.waterY;
    put3(fu.sunColor, p.sunColor);
    put3(fu.skyColor, p.skyColor);
    put3(fu.groundColor, p.groundColor);
    fu.shadowStrength = shadowOn_ ? p.shadowStrength : 0.f;
    fu.shadowTexel = 1.f / static_cast<f32>(shadowSize_);
    fu.shadowOffset = p.shadowOffset;
    fu.shadowFadeStart = p.shadowFadeStart;
    fu.shadowFadeEnd = p.shadowFadeEnd;
    fu.shadowBias = p.shadowBias;
    fu.detailOn = p.textures ? 1.f : 0.f;
    std::memcpy(fu.shadowViewProj, p.shadowViewProj.m, sizeof fu.shadowViewProj);
    std::memcpy(fu.layerInfo, layerInfo_, sizeof fu.layerInfo);
    // Uniform-Slots gelten ueber Pipeline-Wechsel hinweg fuer den ganzen Command-Buffer: einmal reicht.
    pushSceneUniforms(cmd, p.viewProj, p.time);
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof fu);
    // Ebenso die beiden Texturen: Schattenkarte auf Platz 0, Texturschichten auf Platz 1 (mesh.frag liest beide,
    // water3d.frag nur die erste, mask.frag keine).
    const SDL_GPUTextureSamplerBinding tsb[2] = {{shadowTex_, shadowSampler_}, {matTex_, matSampler_}};
    SDL_BindGPUFragmentSamplers(pass, 0, tsb, 2);
    bound_ = nullptr;
}

bool MeshRenderer::beginShadow(SDL_GPUCommandBuffer* cmd, const Mat4& lightViewProj, f32 time) {
    if (!shadowOn_ || !shadowTex_ || !shadowPipelines_[0] || !shadowPipelines_[1]) return false;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = shadowTex_;
    depth.clear_depth = 1.f;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.cycle = true;
    pass_ = SDL_BeginGPURenderPass(cmd, nullptr, 0, &depth);
    if (!pass_) return false;
    cmd_ = cmd;
    bound_ = nullptr;
    pushSceneUniforms(cmd, lightViewProj, time);
    return true;
}

void MeshRenderer::drawShadow(const Mesh& m) {
    if (!m.valid() || !pass_) return;
    bind(shadowPipelines_[0]);
    const SDL_GPUBufferBinding vb{m.vbo, 0}, ib{m.ibo, 0};
    SDL_BindGPUVertexBuffers(pass_, 0, &vb, 1);
    SDL_BindGPUIndexBuffer(pass_, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_DrawGPUIndexedPrimitives(pass_, m.indexCount, 1, 0, 0, 0);
    ++drawCalls_;
}

void MeshRenderer::drawModelsShadow(const Mesh& models, std::span<const ModelDraw> draws) { drawModelsWith(shadowPipelines_[1], models, draws); }

void MeshRenderer::endShadow() {
    if (pass_) SDL_EndGPURenderPass(pass_);
    pass_ = nullptr;
    cmd_ = nullptr;
    bound_ = nullptr;
}

void MeshRenderer::bind(SDL_GPUGraphicsPipeline* p) {
    if (p == bound_) return;
    SDL_BindGPUGraphicsPipeline(pass_, p);
    bound_ = p;
}

void MeshRenderer::draw(const Mesh& m) {
    if (!m.valid()) return;
    bind(pipelines_[Opaque]);
    const SDL_GPUBufferBinding vb{m.vbo, 0}, ib{m.ibo, 0};
    SDL_BindGPUVertexBuffers(pass_, 0, &vb, 1);
    SDL_BindGPUIndexBuffer(pass_, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_DrawGPUIndexedPrimitives(pass_, m.indexCount, 1, 0, 0, 0);
    ++drawCalls_;
}

void MeshRenderer::drawDynamic(Layer layer) {
    const Range& r = ranges_[layer];
    if (r.indexCount == 0 || !dynVbo_) return;
    bind(pipelines_[layer]);
    const SDL_GPUBufferBinding vb{dynVbo_, 0}, ib{dynIbo_, 0};
    SDL_BindGPUVertexBuffers(pass_, 0, &vb, 1);
    SDL_BindGPUIndexBuffer(pass_, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_DrawGPUIndexedPrimitives(pass_, r.indexCount, 1, r.firstIndex, r.vertexOffset, 0);
    ++drawCalls_;
}

void MeshRenderer::drawModels(const Mesh& models, std::span<const ModelDraw> draws, bool translucent) {
    drawModelsWith(modelPipelines_[translucent ? 1 : 0], models, draws);
}

void MeshRenderer::drawModelsMask(const Mesh& models, std::span<const ModelDraw> draws) { drawModelsWith(maskPipeline_, models, draws); }

void MeshRenderer::drawModelsWith(SDL_GPUGraphicsPipeline* p, const Mesh& models, std::span<const ModelDraw> draws) {
    if (!p || !models.valid() || draws.empty() || instCount_ == 0 || !instVbo_) return;
    bind(p);
    const SDL_GPUBufferBinding vbs[2] = {{models.vbo, 0}, {instVbo_, 0}};
    const SDL_GPUBufferBinding ib{models.ibo, 0};
    SDL_BindGPUVertexBuffers(pass_, 0, vbs, 2);
    SDL_BindGPUIndexBuffer(pass_, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (const ModelDraw& d : draws) {
        if (d.indexCount == 0 || d.instanceCount == 0 || d.firstInstance + d.instanceCount > instCount_) continue;
        SDL_DrawGPUIndexedPrimitives(pass_, d.indexCount, d.instanceCount, d.firstIndex, 0, d.firstInstance);
        ++drawCalls_;
    }
}

void MeshRenderer::end() {
    pass_ = nullptr;
    cmd_ = nullptr;
    bound_ = nullptr;
}

} // namespace neuland::gfx
