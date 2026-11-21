// 3D-Renderpfad (--render3d, Devlog 052): Vertex = Weltposition + Farbe, eine Matrix.
// Keine Normale im Vertex — mesh.frag leitet sie aus den Ableitungen der Weltposition ab.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Vertex-Uniforms: register(b0, space1)   (SPIR-V: set 1, binding 0)

cbuffer Scene : register(b0, space1)
{
    float4x4 viewProj; // spaltenweise abgelegt, clip = viewProj * welt (gfx/math3d.h)
};

struct VSInput
{
    [[vk::location(0)]] float3 pos   : TEXCOORD0; // Welt: x = Tile-x, y = Hoehe, z = Tile-y
    [[vk::location(1)]] float4 color : TEXCOORD1; // RGBA, UBYTE4_NORM, nicht vormultipliziert
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

VSOutput main(VSInput input)
{
    VSOutput o;
    o.position = mul(viewProj, float4(input.pos, 1.0));
    o.wpos = input.pos;
    o.color = input.color;
    return o;
}
