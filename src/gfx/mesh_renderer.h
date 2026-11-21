#pragma once
#include "core/types.h"
#include "gfx/math3d.h"
#include "gfx/mesh_builder.h"

#include <SDL3/SDL_gpu.h>

#include <span>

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

// Eine Instanz eines Modells (model.vert.hlsl): 3x4-Matrix zeilenweise wie gfx::Affine, Toenung und Parteifarbe.
struct ModelInstance {
    f32 m[12];
    u32 tint;  // rgb = Zielfarbe, a = Staerke der Mischung (0 = unveraendert)
    u32 party; // rgb = Parteifarbe, a = Deckkraft (255 = deckend; darunter nur in der halbtransparenten Liste sinnvoll)
};
static_assert(sizeof(ModelInstance) == 56);

// Ein Draw-Call: ein Indexbereich des Modellnetzes mal ein zusammenhaengender Bereich des Instanzpuffers.
struct ModelDraw {
    u32 firstIndex = 0, indexCount = 0;
    u32 firstInstance = 0, instanceCount = 0;
};

// GPU-Seite der 3D-Szene (Devlog 052): drei Pipelines (opak, Wasser, halbtransparent) ueber
// demselben Vertexformat (gfx::MeshVertex), statische Netze (Gelaende-Chunks, das Modellnetz) und ein dynamischer
// Puffer, der je Frame aus drei Schichten neu gefuellt wird. Seit Devlog 053 dazu instanzierte Modelle: ein Netz,
// ein Instanzpuffer je Frame, ein Draw-Call je Modellteil.
// Reihenfolge im Szene-Pass (der Aufrufer bestimmt sie): opak (Gelaende, dynamisch, Modelle), dann Wasser, dann
// halbtransparent (dynamisch, Modelle) — die letzten beiden Gruppen testen die Tiefe, schreiben sie aber nicht.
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

    // `mask` = Farbformat der Kontur-Maske (gfx::OutlinePass::kMaskFormat): dorthin zeichnet drawModelsMask.
    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, SDL_GPUTextureFormat mask);
    void shutdown();

    // Uploads: alles zwischen beginUploads und endUploads laeuft in *einem* Copy-Pass. Ausserhalb eines Render-Pass.
    void beginUploads(SDL_GPUCommandBuffer* cmd);
    Mesh createMesh(const MeshBuilder& b);              // leeres Netz -> ungueltiges Mesh
    void setDynamic(Layer layer, const MeshBuilder& b); // je Frame; nicht gesetzte Schichten sind leer
    void setInstances(std::span<const ModelInstance> instances); // je Frame; laedt sofort in den Instanzpuffer
    void endUploads();
    void release(Mesh& m);

    // Zeichnen, innerhalb des Szene-Passes, zwischen begin und end. Jeder Aufruf bindet seine Pipeline selbst.
    void begin(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SceneParams& p);
    void draw(const Mesh& m);     // statisches Netz, opak
    void drawDynamic(Layer layer); // eine Schicht des dynamischen Puffers
    // Instanzierte Modelle aus `models` (dem Netz eines gfx::ModelSet) mit den Instanzen aus setInstances.
    void drawModels(const Mesh& models, std::span<const ModelDraw> draws, bool translucent);
    // Dieselben Instanzen in eine Maske: ein Pass ohne Tiefenziel und ohne MSAA im Format `mask` aus init()
    // (gfx::OutlinePass::beginMask). Geschrieben wird Alpha 1, wo das Modell liegt — ausser unterhalb von
    // SceneParams::waterY des begin()-Aufrufs (mask.frag): dort setzt der Aufrufer die Hoehe ein, unter der das
    // Modell im Boden bzw. im Wasser steckt.
    void drawModelsMask(const Mesh& models, std::span<const ModelDraw> draws);
    void end();

    u32 dynamicVertices() const { return dynVerts_; }
    u32 dynamicIndices() const { return dynIndices_; }
    u32 instances() const { return instCount_; }
    u32 drawCalls() const { return drawCalls_; } // dieses Frames, ueber alle Paesse
    u64 staticBytes() const { return staticBytes_; } // lebende statische Netze (VRAM)

private:
    struct Target { // wohin eine Pipeline zeichnet: Farbformat, Sample-Zahl, mit oder ohne Tiefenziel
        SDL_GPUTextureFormat format;
        SDL_GPUSampleCount samples;
        bool depth;
    };
    SDL_GPUGraphicsPipeline* makePipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, bool blend, bool depthWrite, bool instanced, Target target);
    void drawModelsWith(SDL_GPUGraphicsPipeline* p, const Mesh& models, std::span<const ModelDraw> draws);
    bool growDynamic(u32 vertBytes, u32 indexBytes);
    bool growInstances(u32 bytes);
    void bind(SDL_GPUGraphicsPipeline* p);

    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUTextureFormat color_ = SDL_GPU_TEXTUREFORMAT_INVALID, depth_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUSampleCount samples_ = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUGraphicsPipeline* pipelines_[LayerCount] = {nullptr, nullptr, nullptr};
    SDL_GPUGraphicsPipeline* modelPipelines_[2] = {nullptr, nullptr}; // [0] opak, [1] halbtransparent
    SDL_GPUGraphicsPipeline* maskPipeline_ = nullptr;                 // Modelle in die Kontur-Maske
    SDL_GPUGraphicsPipeline* bound_ = nullptr;                        // im laufenden Pass gebunden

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
    // Instanzpuffer (Vertex-Slot 1 der Modell-Pipelines)
    SDL_GPUBuffer* instVbo_ = nullptr;
    SDL_GPUTransferBuffer* instTbo_ = nullptr;
    u32 instCap_ = 0; // Bytes
    u32 instCount_ = 0;
    u32 drawCalls_ = 0;
    u64 staticBytes_ = 0;
};

} // namespace anno::gfx
