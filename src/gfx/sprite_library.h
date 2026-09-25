#pragma once
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/raster_worker.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace anno::gfx {

using SpriteId = u16;
constexpr SpriteId kInvalidSprite = 0xFFFF;

// Vier Blickvarianten eines Footprint-Sprites fuer die Kartendrehung (Devlog 034): Index = Drehung 0..3.
// Gezeichnete Varianten heissen <name>_r1/_r2/_r3.svg; fehlt eine, springt der Rueckfall ein: r2 = Basis,
// r1/r3 = Basis horizontal gespiegelt (Footprint transponiert, s. iso.h). Spaeter waehlt (Building::rot + Blick) & 3.
struct RotatedSprite {
    SpriteId id[4] = {kInvalidSprite, kInvalidSprite, kInvalidSprite, kInvalidSprite};
    bool mirror[4] = {false, false, false, false};
    SpriteId base() const { return id[0]; }
    bool valid() const { return id[0] != kInvalidSprite; }
    // Gibt es *gezeichnete* Varianten, oder ist alles Rueckfall (Basis/gespiegelt)? Entscheidet, wie viele
    // Drehstufen die Gebaeude-Rotation anbietet (M23.5, game/build_mode.h: buildRotSteps).
    bool drawnViews() const { return id[1] != id[0] || id[2] != id[0] || id[3] != id[0]; }
    // Ist die Ansicht k *gezeichnet* oder der Rueckfall aufs Basisbild? Entscheidet, nach welcher Geometrie
    // Anbauten verankert werden (gfx::footprintPointToView): beim Rueckfall gilt die des Basisbilds.
    bool drawnView(int k) const { return id[k & 3] != id[0] || (k & 3) == 0; }
};

// Verwaltet alle SVG-Sprites: Name -> Datei, pro Scale-Stufe ein Atlas, lazy Rasterisierung mit Disk-Cache.
// Sprite-Namen sind Pfade relativ zu assets/svg ohne Endung, z.B. "tiles/grass".
//
// Seit M23.2 rastert nicht die Library, sondern ein `RasterWorker` (eigener Thread, gfx/raster_worker.h):
// `get()` reiht einen fehlenden Sprite als *dringend* ein und liefert bis zur Ankunft eine ungueltige Region
// (der Batch verwirft sie), `prewarm()` reiht eine ganze Stufe als Hintergrund ein, `integrate()` packt die
// fertigen Bitmaps einmal je Frame in den Atlas. Atlas, Regionen und GPU sieht nur der Main-Thread.
class SpriteLibrary {
public:
    struct Stats {
        u32 sprites = 0;
        u32 levels = 0;
        u32 rasterized = 0;   // in dieser Session neu gerastert
        u32 cacheHits = 0;    // aus Disk-Cache geladen
        u32 failed = 0;       // Rasterisierung fehlgeschlagen (wird nicht erneut versucht)
    };

    bool init(SDL_GPUDevice* dev, RasterWorker* worker, const std::string& svgRoot);
    void shutdown();

    SpriteId find(std::string_view name) const;
    // Basis + Drehvarianten (<name>_r1.._r3, sonst Rueckfall — s. RotatedSprite). Ungueltig, wenn die Basis fehlt.
    RotatedSprite findRotated(std::string_view name) const;
    const std::string& name(SpriteId id) const { return names_[id]; }

    // Liefert die Region fuer (Sprite, Scale). Fehlt sie, wird sie dringend angefordert und bis zur Ankunft
    // eine ungueltige Region geliefert. scale wird auf 1/256 gerundet.
    const SpriteRegion& get(SpriteId id, f32 scale);

    // Fertige Bitmaps des Workers in die Atlanten packen — einmal je Frame, vor dem ersten get() des Frames,
    // damit Ankoemmlinge noch im selben Frame gezeichnet werden.
    //
    // `urgentScale` ist die gerade gezeigte Stufe: deren Ergebnisse werden sofort gepackt, die einer vorgewaermten
    // Stufe erst, wenn sie vollstaendig ist (nie vorgewaermte Stufen, etwa die HUD-Skala, ebenfalls sofort). `maxBytes` deckelt, wie viel je Aufruf kopiert wird (0 = alles).
    // Beides zusammen entscheidet ueber die Zahl der Atlas-Seiten — die Begruendung steht in der .cpp und ist
    // kein Detail: falsch herum gebaut kostet es eine 4096er-Seite, also 16 MB CPU und 64 MB GPU.
    void integrate(f32 urgentScale, usize maxBytes = 0);

    // Alle Atlanten hochladen — vor dem Render-Pass.
    void flush(SDL_GPUCommandBuffer* cmd);

    // Vorwaermen (M9/M23.2): alle noch fehlenden Sprites der Stufe als Hintergrund-Jobs einreihen. Idempotent
    // und billig — Game ruft das je Frame fuer die Nachbar-Zoomstufen, damit der Stufenwechsel nicht ruckelt.
    void prewarm(f32 scale);

    // Start: alle Sprites der Stufe dringend anfordern und auf den Worker warten (Ladebild-Ersatz) — der
    // erste Frame und das Menue ploppen nicht.
    void warmBlocking(f32 scale);

    // Alpha eines Pixels der Region von (Sprite, Scale) — Treffertest gegen die Silhouette (Devlog 038).
    // Ist die Region noch nicht da, kommt 0: was nicht gezeichnet ist, kann auch nicht getroffen werden.
    u8 alphaAt(SpriteId id, f32 scale, u32 px, u32 py);
    // Kantenlaenge einer Atlas-Seite dieser Stufe (Texelgroesse fuer die Kontur-Pipeline).
    u32 atlasPageSize(f32 scale);

    const Stats& stats() const { return stats_; }
    u32 pageCount(f32 scale);
    // Atlas-Seiten ueber *alle* Stufen — die Zahl, an der das Speicherbudget haengt (je 4096er-Seite 16 MB CPU
    // und 64 MB GPU). pageCount(scale) zeigt nur eine Stufe und taugt dafuer nicht.
    u32 pageCountTotal() const;
    // Speicher aller Atlas-Seiten: CPU = Alpha-Kopie fuer den Treffertest, GPU = die RGBA-Texturen.
    usize atlasCpuBytes() const;
    usize atlasGpuBytes() const;
    // Gibt es diese Stufe schon? Im Gegensatz zu allem anderen hier legt das *keine* an — siehe level().
    bool hasLevel(f32 scale) const;
    // Sind alle vorgewaermten Stufen vollstaendig eingepackt? Fuer die einmalige Log-Zeile beim Start und
    // als Messpunkt ("ab wann ruckelt kein Zoomwechsel mehr"). Fehlgeschlagene Sprites zaehlen als erledigt.
    bool prewarmDone() const;
    bool dumpAtlas(f32 scale, u32 page, const std::string& pngPath);

private:
    enum : u8 { kMissing = 0, kRequested = 1, kFailed = 2 };
    struct Level {
        u32 key = 0; // scale * 256
        f32 scale = 1.f;
        SpriteAtlas atlas;
        std::vector<SpriteRegion> regions; // index = SpriteId
        std::vector<u8> state;             // index = SpriteId; nur fuer ungueltige Regionen von Belang
        bool prewarmQueued = false;        // alle fehlenden Sprites sind bereits eingereiht
        u32 packed = 0;                    // eingepackt oder endgueltig gescheitert
        u32 waiting = 0;                   // Kladde von integrate(): wartende Ergebnisse dieser Stufe
    };

    // Achtung: level() ist *nicht* harmlos — eine neue Stufe kostet eine 4096er-Atlas-Seite (16 MB CPU
    // nullen + 4096er-Textur, ~18 ms auf dem Main-Thread). Jeder oeffentliche Einstieg mit einem fremden
    // Scale legt also eine an: get, alphaAt, atlasPageSize, pageCount, dumpAtlas, prewarm, warmBlocking.
    // Wer nur wissen will, ob es die Stufe gibt, nimmt hasLevel().
    Level& level(f32 scale);
    Level* levelByKey(u32 key);
    const Level* levelByKey(u32 key) const;
    void request(Level& l, SpriteId id, bool urgent);
    std::string cacheFile(SpriteId id, u32 key) const;

    SDL_GPUDevice* dev_ = nullptr;
    RasterWorker* worker_ = nullptr;
    std::vector<std::string> names_;
    std::vector<std::string> files_;
    std::vector<u64> fileHash_;
    std::unordered_map<std::string, SpriteId> byName_;
    std::vector<Level> levels_;
    usize lastLevel_ = 0; // Merker fuer level(): innerhalb eines Frames ist scale konstant
    bool atlasFull_ = false; // eine Seitenanlage ist gescheitert: keine weiteren Stufen mehr versuchen
    // Fertige, noch nicht eingepackte Ergebnisse. Bleibt ueber Frames stehen: was das Byte-Budget von
    // integrate() nicht mehr hergibt, wartet hier auf den naechsten Frame.
    std::vector<RasterResult> pending_;
    SpriteRegion invalid_{};
    Stats stats_;
};

} // namespace anno::gfx
