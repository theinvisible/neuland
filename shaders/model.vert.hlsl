// 3D-Renderpfad (Devlog 053): instanzierte Modelle. Das Netz liegt einmal im Speicher (gfx::ModelSet), je Instanz
// kommen eine 3x4-Matrix, eine Toenung und die Parteifarbe dazu. Fragment-Shader ist mesh.frag.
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
    // je Instanz (gfx::ModelInstance):
    [[vk::location(2)]] float4 row0  : TEXCOORD2; // welt = (row0, row1, row2) * (pos, 1)
    [[vk::location(3)]] float4 row1  : TEXCOORD3;
    [[vk::location(4)]] float4 row2  : TEXCOORD4;
    [[vk::location(5)]] float4 tint  : TEXCOORD5; // rgb = Zielfarbe, a = Staerke (Auswahl, Treffer, Ghost)
    [[vk::location(6)]] float4 party : TEXCOORD6; // rgb = Parteifarbe, a = Deckkraft der Instanz
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

VSOutput main(VSInput input)
{
    float4 p = float4(input.pos, 1.0);
    float3 w = float3(dot(input.row0, p), dot(input.row1, p), dot(input.row2, p));
    float3 c = lerp(input.party.rgb * input.color.rgb, input.color.rgb, input.color.a);
    c = lerp(c, input.tint.rgb, input.tint.a);

    VSOutput o;
    o.position = mul(viewProj, float4(w, 1.0));
    o.wpos = w;
    o.color = float4(c, input.party.a);
    return o;
}
