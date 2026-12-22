// 3D-Szene (Devlog 053): instanzierte Modelle. Das Netz liegt einmal im Speicher (gfx::ModelSet), je Instanz
// kommen eine 3x4-Matrix, eine Toenung und die Parteifarbe dazu. Fragment-Shader ist mesh.frag — oder depth.frag,
// wenn dieser Shader mit der Matrix der Sonne die Schattenkarte zeichnet.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Vertex-Uniforms: register(b0, space1)   (SPIR-V: set 1, binding 0)

cbuffer Scene : register(b0, space1)
{
    float4x4 viewProj;
};

struct VSInput
{
    [[vk::location(0)]] float3 pos   : TEXCOORD0; // Modellkoordinaten
    [[vk::location(1)]] float4 color : TEXCOORD1; // rgb; a = 1: eigene Farbe, a = 0: Parteifarbe * rgb
    [[vk::location(2)]] float4 mat   : TEXCOORD2; // Material, UBYTE4_NORM (gfx/mesh_builder.h: matLayer)
    // je Instanz (gfx::ModelInstance):
    [[vk::location(3)]] float4 row0  : TEXCOORD3; // welt = (row0, row1, row2) * (pos, 1)
    [[vk::location(4)]] float4 row1  : TEXCOORD4;
    [[vk::location(5)]] float4 row2  : TEXCOORD5;
    [[vk::location(6)]] float4 tint  : TEXCOORD6; // rgb = Zielfarbe, a = Staerke (Treffer, Ghost); a = 0: rgb = lawn, see below
    [[vk::location(7)]] float4 party : TEXCOORD7; // rgb = Parteifarbe, a = Deckkraft der Instanz
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
    float3 tpos     : TEXCOORD2; // Punkt, an dem die Textur haengt: Modellkoordinaten — sie faehrt und dreht sich mit; lawns: world
    float4 mat      : TEXCOORD3;
};

VSOutput main(VSInput input)
{
    float4 p = float4(input.pos, 1.0);
    float3 w = float3(dot(input.row0, p), dot(input.row1, p), dot(input.row2, p));
    float3 c = lerp(input.party.rgb * input.color.rgb, input.color.rgb, input.color.a);
    // Lawns: material terrain:grass, always layer 1. Their texture hangs at the world, like that of the ground around them — it does
    // not repeat every tile, so on a pasture that spans several (Devlog 105) every edge between two would show.
    bool lawn = input.mat.a == 0.0 && abs(input.mat.r * 255.0 - 1.0) < 0.5;
    // Without a tint its rgb, unless black, is the colour of the lawns: on a warm island the
    // yards are as parched as the ground around them (Devlog 104). Lighter and darker lawns keep their difference.
    if (input.tint.a == 0.0 && any(input.tint.rgb > 0.0) && lawn)
        c = input.tint.rgb * (dot(c, float3(0.30, 0.59, 0.11)) / 0.609); // 0.609 = brightness of the usual lawn, #8fae5c
    c = lerp(c, input.tint.rgb, input.tint.a);

    VSOutput o;
    o.position = mul(viewProj, float4(w, 1.0));
    o.wpos = w;
    o.color = float4(c, input.party.a);
    o.tpos = lawn ? w : input.pos;
    o.mat = input.mat;
    return o;
}
