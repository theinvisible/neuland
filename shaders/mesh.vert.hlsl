// 3D-Szene (Devlog 052): Vertex = Weltposition + Farbe + Material, eine Matrix.
// Keine Normale im Vertex — mesh.frag leitet sie aus den Ableitungen der Weltposition ab.
// Derselbe Shader zeichnet die Schattenkarte: dann ist viewProj die Matrix der Sonne (Fragment: depth.frag).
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
    [[vk::location(2)]] float4 mat   : TEXCOORD2; // Material, UBYTE4_NORM (gfx/mesh_builder.h: matLayer/matSplat)
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
    float3 tpos     : TEXCOORD2; // Punkt, an dem die Textur haengt: hier die Weltposition
    float4 mat      : TEXCOORD3;
};

VSOutput main(VSInput input)
{
    VSOutput o;
    o.position = mul(viewProj, float4(input.pos, 1.0));
    o.wpos = input.pos;
    o.color = input.color;
    o.tpos = input.pos;
    o.mat = input.mat;
    return o;
}
