#pragma once
#include "core/types.h"
#include "gfx/math3d.h"
#include "gfx/mesh_builder.h"

#include <SDL3/SDL_gpu.h>

namespace anno::gfx {

// Was die 3D-Shader je Frame brauchen (mesh.vert / mesh.frag / water3d.frag).
struct SceneParams {
    Mat4 viewProj;
    Vec3 camPos;
    f32 time = 0.f;                    // Sekunden, umlaufend (Wasserwellen)
    Vec3 sunDir{0.45f, 0.80f, 0.40f};  // zur Sonne, wird normiert
    Vec3 fogColor{0.62f, 0.72f, 0.80f};
    f32 fogStart = 100.f, fogEnd = 400.f;
    Vec3 waterDeep{0.07f, 0.21f, 0.37f}; // Farbe, in die alles unter der Wasserlinie mit der Tiefe uebergeht
    f32 waterY = 0.f;                    // Hoehe der Wasserebene (game/terrain3d.h kWaterY)
};

// GPU-Seite des 3D-Renderpfads (--render3d, Devlog 052): drei Pipelines (opak, Wasser, halbtransparent) ueber
// demselben Vertexformat (gfx::MeshVertex), statische Netze (Gelaende-Chunks) und ein dynamischer Puffer, der je
// Frame aus drei Schichten neu gefuellt wird. Reihenfolge im Szene-Pass: statisch opak, dynamisch opak, Wasser,
// halbtransparent — die beiden letzten testen die Tiefe, schreiben sie aber nicht.
class MeshRenderer {
public:
    struct Mesh {
        SDL_GPUBuffer* vbo = nullptr;
        SDL_GPUBuffer* ibo = nullptr;
        u32 indexCount = 0;
        u32 bytes = 0; // Vertices + Indizes, fuer die VRAM-Bilanz
        bool valid() const { return vbo != nullptr && indexCount > 0; }
    };
    enum Layer { Opaque = 0, Water = 1, Alpha = 2, LayerCount = 3 };

    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples);
    void shutdown();

    // Uploads: alles zwischen beginUploads und endUploads laeuft in *einem* Copy-Pass. Ausserhalb eines Render-Pass.
    void beginUploads(SDL_GPUCommandBuffer* cmd);
    Mesh createMesh(const MeshBuilder& b);              // leeres Netz -> ungueltiges Mesh
    void setDynamic(Layer layer, const MeshBuilder& b); // je Frame; nicht gesetzte Schichten sind leer
    void endUploads();
    void release(Mesh& m);

    // Zeichnen, innerhalb des Szene-Passes: begin, beliebig viele statische Netze, dann die dynamischen Schichten.
    void begin(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SceneParams& p);
    void draw(const Mesh& m);
    void drawDynamic();

    u32 dynamicVertices() const { return dynVerts_; }
    u32 dynamicIndices() const { return dynIndices_; }
    u64 staticBytes() const { return staticBytes_; } // lebende statische Netze (VRAM)

private:
    SDL_GPUGraphicsPipeline* makePipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, bool blend, bool depthWrite);
    bool growDynamic(u32 vertBytes, u32 indexBytes);

    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUTextureFormat color_ = SDL_GPU_TEXTUREFORMAT_INVALID, depth_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUSampleCount samples_ = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUGraphicsPipeline* pipelines_[LayerCount] = {nullptr, nullptr, nullptr};

    SDL_GPUCommandBuffer* cmd_ = nullptr; // nur zwischen beginUploads/endUploads bzw. begin/drawDynamic
    SDL_GPUCopyPass* copy_ = nullptr;
    SDL_GPURenderPass* pass_ = nullptr;

    // Dynamischer Puffer: Vertices und Indizes aller Schichten hintereinander, ein Transfer-Buffer fuer beides.
    SDL_GPUBuffer* dynVbo_ = nullptr;
    SDL_GPUBuffer* dynIbo_ = nullptr;
    SDL_GPUTransferBuffer* dynTbo_ = nullptr;
    u32 dynVertCap_ = 0, dynIndexCap_ = 0; // Bytes
    const MeshBuilder* pending_[LayerCount] = {nullptr, nullptr, nullptr};
    struct Range {
        u32 firstIndex = 0, indexCount = 0;
        i32 vertexOffset = 0;
    };
    Range ranges_[LayerCount];
    u32 dynVerts_ = 0, dynIndices_ = 0;
    u64 staticBytes_ = 0;
};

} // namespace anno::gfx
