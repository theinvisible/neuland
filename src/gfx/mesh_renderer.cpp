#include "gfx/mesh_renderer.h"

#include "core/log.h"
#include "gfx/shader.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace anno::gfx {

namespace {
// cbuffer Light in mesh.frag.hlsl / water3d.frag.hlsl: vier mal float3 + float, je 16 Byte.
struct FragUniforms {
    f32 camPos[3];
    f32 time;
    f32 sunDir[3];
    f32 fogStart;
    f32 fogColor[3];
    f32 fogEnd;
    f32 waterDeep[3];
    f32 waterY;
};
static_assert(sizeof(FragUniforms) == 64);
} // namespace

bool MeshRenderer::init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples,
                        SDL_GPUTextureFormat mask) {
    dev_ = dev;
    color_ = color;
    depth_ = depth;
    samples_ = samples;
    SDL_GPUShader* vs = loadShader(dev, "mesh.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* mvs = loadShader(dev, "model.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader* fs = loadShader(dev, "mesh.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader* wfs = loadShader(dev, "water3d.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader* kfs = loadShader(dev, "mask.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    if (vs && mvs && fs && wfs && kfs) {
        const Target scene{color_, samples_, true};
        pipelines_[Opaque] = makePipeline(vs, fs, false, true, false, scene);
        pipelines_[Water] = makePipeline(vs, wfs, true, false, false, scene);
        pipelines_[Alpha] = makePipeline(vs, fs, true, false, false, scene);
        modelPipelines_[0] = makePipeline(mvs, fs, false, true, true, scene);
        modelPipelines_[1] = makePipeline(mvs, fs, true, false, true, scene);
        maskPipeline_ = makePipeline(mvs, kfs, false, false, true, Target{mask, SDL_GPU_SAMPLECOUNT_1, false});
    }
    if (vs) SDL_ReleaseGPUShader(dev, vs);
    if (mvs) SDL_ReleaseGPUShader(dev, mvs);
    if (fs) SDL_ReleaseGPUShader(dev, fs);
    if (wfs) SDL_ReleaseGPUShader(dev, wfs);
    if (kfs) SDL_ReleaseGPUShader(dev, kfs);
    if (!pipelines_[Opaque] || !pipelines_[Water] || !pipelines_[Alpha] || !modelPipelines_[0] || !modelPipelines_[1] || !maskPipeline_) {
        log::error("mesh pipelines failed: {}", SDL_GetError());
        return false;
    }
    if (!growInstances(64u * 1024u)) return false;
    return growDynamic(256u * 1024u, 256u * 1024u);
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

    SDL_GPUVertexAttribute attrs[7]{};
    attrs[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(MeshVertex, x)};
    attrs[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeshVertex, color)};
    attrs[2] = {2, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m)};
    attrs[3] = {3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m) + 16};
    attrs[4] = {4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(ModelInstance, m) + 32};
    attrs[5] = {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ModelInstance, tint)};
    attrs[6] = {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ModelInstance, party)};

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
    info.vertex_input_state.num_vertex_attributes = instanced ? 7 : 2;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    // Kein Culling: der Shader dreht die Normale zum Betrachter, die Umlaufrichtung ist damit frei (mesh_builder.h).
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.multisample_state.sample_count = target.samples;
    info.depth_stencil_state.enable_depth_test = target.depth;
    info.depth_stencil_state.enable_depth_write = target.depth && depthWrite;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    info.target_info.color_target_descriptions = &colorTarget;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = target.depth;
    if (target.depth) info.target_info.depth_stencil_format = depth_;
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
    // Uniform-Slots gelten ueber Pipeline-Wechsel hinweg fuer den ganzen Command-Buffer: einmal reicht.
    SDL_PushGPUVertexUniformData(cmd, 0, p.viewProj.m, sizeof p.viewProj.m);
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof fu);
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

} // namespace anno::gfx
