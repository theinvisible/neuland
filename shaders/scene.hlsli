// Gemeinsamer Kopf der Fragment-Shader der 3D-Szene (mesh.frag, water3d.frag, mask.frag): was gfx::MeshRenderer::begin
// je Pass einmal hochlaedt. Das C++-Gegenstueck ist FragUniforms in gfx/mesh_renderer.cpp — beide muessen Feld fuer
// Feld uebereinstimmen.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

cbuffer Light : register(b0, space3)
{
    float3 camPos;      float time;           // time in Sekunden, umlaufend (Periode 20*pi)
    float3 sunDir;      float fogStart;       // sunDir zeigt *zur* Sonne, normiert
    float3 fogColor;    float fogEnd;
    float3 waterDeep;   float waterY;         // Farbe tiefen Wassers, Hoehe der Wasserebene
    float3 sunColor;    float shadowStrength; // 0 = keine Schatten, 1 = im Schatten bleibt nur das Streulicht
    float3 skyColor;    float shadowTexel;    // 1 / Kantenlaenge der Schattenkarte
    float3 groundColor; float shadowOffset;   // so weit rueckt der Messpunkt entlang der Normale von der Flaeche ab (Tiles)
    float  shadowFadeStart;                   // ab dieser Entfernung vom Auge blendet der Schatten aus ...
    float  shadowFadeEnd;                     // ... und hier ist er weg (dahinter reicht die Schattenkarte nicht)
    float  shadowBias;                        // Abzug von der Vergleichstiefe
    float  detailOn;                          // 1 = Texturen, 0 = nur die Farbe der Flaeche
    float4x4 shadowViewProj;                  // Welt -> Clip-Raum der Sonne, spaltenweise wie viewProj
    float4 layerInfo[32];                     // je Texturschicht: xy = Wiederholungen je Tile, z = Staerke
};
