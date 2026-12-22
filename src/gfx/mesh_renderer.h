#pragma once
#include "core/types.h"
#include "gfx/math3d.h"
#include "gfx/mesh_builder.h"
#include "gfx/texture_gen.h"

#include <SDL3/SDL_gpu.h>

#include <span>

namespace neuland::gfx {

// Was die 3D-Shader je Frame brauchen (mesh.vert / mesh.frag / water3d.frag).
struct SceneParams {
    Mat4 viewProj;
    Vec3 camPos;
    f32 time = 0.f;                    // Sekunden, umlaufend (Wasserwellen)
    Vec3 sunDir{-0.62f, 0.72f, 0.30f}; // zur Sonne, wird normiert
    Vec3 fogColor{0.62f, 0.72f, 0.80f};
    f32 fogStart = 100.f, fogEnd = 400.f;
    Vec3 waterDeep{0.07f, 0.21f, 0.37f}; // Farbe, in die alles unter der Wasserlinie mit der Tiefe uebergeht
    f32 waterY = 0.f;                    // Hoehe der Wasserebene (game/terrain3d.h kWaterY)
    // Licht (data::LightDef aus models.json): Sonne auf einer ihr zugewandten Flaeche, Streulicht von oben und unten.
    Vec3 sunColor{0.84f, 0.77f, 0.66f};
    Vec3 skyColor{0.43f, 0.48f, 0.58f};
    Vec3 groundColor{0.27f, 0.26f, 0.30f};
    // Schatten (Devlog 056): die Matrix der Sonne, mit der die Schattenkarte dieses Frames gezeichnet wurde
    // (gfx/shadow_fit.h). shadowStrength 0 = der Pass liest die Karte nicht (keine Schatten, Vorschaubilder).
    Mat4 shadowViewProj;
    f32 shadowStrength = 0.f;
    f32 shadowOffset = 0.f;                         // Abstand des Messpunkts von der Flaeche, in Tiles
    f32 shadowBias = 0.f;                           // Abzug von der Vergleichstiefe (0..1)
    f32 shadowFadeStart = 1e9f, shadowFadeEnd = 2e9f; // Entfernung vom Auge, ueber die der Schatten ausblendet
    bool textures = true;                           // false: nur die Farbe der Flaechen (F1-Schalter)
};

// Eine Instanz eines Modells (model.vert.hlsl): 3x4-Matrix zeilenweise wie gfx::Affine, Toenung und Parteifarbe.
struct ModelInstance {
    f32 m[12];
    u32 tint;  // rgb = Zielfarbe, a = Staerke der Mischung (0 = unveraendert, but rgb != 0 then recolours the lawns, model.vert.hlsl)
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
// ein Instanzpuffer je Frame, ein Draw-Call je Modellteil. Seit Devlog 056 gehoeren ihm ausserdem die beiden
// Texturen, die mesh.frag liest: die Schattenkarte der Sonne (ein eigener Pass nur mit Tiefe, vor dem Szene-Pass)
// und die Texturschichten der Materialien.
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
    // `shadowSize` = Kantenlaenge der Schattenkarte in Texeln; 0 = keine Schatten (die Karte bleibt winzig und leer).
    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, SDL_GPUTextureFormat mask,
              u32 shadowSize);
    void shutdown();
    u32 shadowSize() const { return shadowOn_ ? shadowSize_ : 0; }
    // Im Betrieb umstellen (Devlog 057), ausserhalb eines Frames. setShadowSize legt nur die Tiefentextur neu an (das
    // Format bleibt, die Pipelines also auch); setSamples baut die Pipelines des Szene-Passes fuer eine andere
    // Kantenglaettung neu. Netze, Instanzen und Texturschichten bleiben, wie sie sind.
    bool setShadowSize(u32 size);
    bool setSamples(SDL_GPUSampleCount samples);

    // Uploads: alles zwischen beginUploads und endUploads laeuft in *einem* Copy-Pass. Ausserhalb eines Render-Pass.
    void beginUploads(SDL_GPUCommandBuffer* cmd);
    Mesh createMesh(const MeshBuilder& b);              // leeres Netz -> ungueltiges Mesh
    void setDynamic(Layer layer, const MeshBuilder& b); // je Frame; nicht gesetzte Schichten sind leer
    void setInstances(std::span<const ModelInstance> instances); // je Frame; laedt sofort in den Instanzpuffer
    void setMaterials(const MaterialAtlas& atlas);      // Texturschichten ersetzen (Start, "Modelle neu laden")
    void endUploads();
    void release(Mesh& m);

    // Schattenkarte: ein eigener Pass, der nur Tiefe schreibt, aus Sicht der Sonne (`lightViewProj`). Zwischen
    // beginShadow und endShadow nur drawShadow/drawModelsShadow; false = keine Karte, dann nichts davon aufrufen.
    // Muss vor dem Pass liegen, der die Karte liest (begin mit SceneParams::shadowViewProj = dieselbe Matrix).
    bool beginShadow(SDL_GPUCommandBuffer* cmd, const Mat4& lightViewProj, f32 time);
    void drawShadow(const Mesh& m);
    void drawModelsShadow(const Mesh& models, std::span<const ModelDraw> draws);
    void endShadow();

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
    struct Target { // wohin eine Pipeline zeichnet: Farbformat (INVALID = keins), Sample-Zahl, Tiefenformat (INVALID = keins)
        SDL_GPUTextureFormat format;
        SDL_GPUSampleCount samples;
        SDL_GPUTextureFormat depth;
        bool depthBias = false; // Schattenkarte: Tiefe mit der Neigung der Flaeche nach hinten schieben
    };
    bool initShadowMap(u32 size);
    bool createScenePipelines(); // die fuenf Pipelines des Szene-Passes fuer color_/depth_/samples_; ersetzt vorhandene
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
    SDL_GPUGraphicsPipeline* shadowPipelines_[2] = {nullptr, nullptr}; // [0] Netze, [1] Modelle — nur Tiefe
    // Schattenkarte (Tiefe aus Sicht der Sonne) mit vergleichendem Sampler
    SDL_GPUTexture* shadowTex_ = nullptr;
    SDL_GPUSampler* shadowSampler_ = nullptr;
    SDL_GPUTextureFormat shadowFormat_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    u32 shadowSize_ = 0;
    bool shadowOn_ = false;
    // Texturschichten der Materialien (2D-Array, R8) und was der Shader je Schicht wissen muss
    SDL_GPUTexture* matTex_ = nullptr;
    SDL_GPUSampler* matSampler_ = nullptr;
    f32 layerInfo_[32][4] = {};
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

} // namespace neuland::gfx
