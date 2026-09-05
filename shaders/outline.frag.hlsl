// Auswahl-Kontur (Devlog 038): faerbt den Ring *ausserhalb* der Sprite-Silhouette, das Sprite selbst bleibt frei.
// Gezeichnet wird dieselbe Region, um `radius` Texel aufgeblasen (gfx::inflate) — sonst waere der Ring an der
// buendigen Unterkante und den Seitenecken abgeschnitten. Der Rand, in den getastet wird, ist das Padding der
// Atlas-Zelle und garantiert transparent (SpriteAtlas::add laedt ihn mit hoch).
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2)   (SPIR-V: set 2, binding 0)
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

Texture2D    atlasTex : register(t0, space2);
SamplerState atlasSmp : register(s0, space2);

cbuffer Outline : register(b0, space3)
{
    float2 texel;  // 1 / Atlas-Seitengroesse
    float  radius; // Ringbreite in Texeln, ganzzahlig (gfx::kOutlineRadius, <= Atlas-Padding)
    float  pad0;
};

struct PSInput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target
{
    float self = atlasTex.Sample(atlasSmp, input.uv).a;
    // Maximum ueber die volle Chebyshev-Nachbarschaft, nicht nur 8 Richtungen: an konvexen Ecken reichte
    // sonst kein Tastpunkt in die Silhouette zurueck und der Ring bekaeme diagonale Loecher.
    int r = (int)radius;
    float nearest = 0.0;
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx)
            nearest = max(nearest, atlasTex.Sample(atlasSmp, input.uv + float2(dx, dy) * texel).a);
    // Tint ist premultiplied (gfx::rgbaPremul), Blend ist ONE / ONE_MINUS_SRC_ALPHA — Deckung skaliert alles.
    return input.color * saturate(nearest - self);
}
