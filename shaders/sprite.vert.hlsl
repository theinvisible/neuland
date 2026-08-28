// Instanced Sprite-Quad. Pro Instanz: Screen-Rect in Pixeln, UV-Rect, Tint.
// 6 Vertices pro Instanz werden aus SV_VertexID erzeugt (kein Vertex-Buffer noetig).
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Vertex-Uniforms: register(b0, space1)   (SPIR-V: set 1, binding 0)

cbuffer Uniforms : register(b0, space1)
{
    float2 viewport;   // Framebuffer-Groesse in Pixeln
    float2 pad0;
};

struct VSInput
{
    [[vk::location(0)]] float4 rect  : TEXCOORD0;   // x, y, w, h in Pixeln
    [[vk::location(1)]] float4 uv    : TEXCOORD1;   // u0, v0, u1, v1
    [[vk::location(2)]] float4 color : TEXCOORD2;   // RGBA, UBYTE4_NORM
    uint vertexId : SV_VertexID;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

VSOutput main(VSInput input)
{
    // Zwei Dreiecke: (0,1,2) (2,1,3) mit Ecken 0=TL 1=TR 2=BL 3=BR
    uint id = input.vertexId;
    uint corner = (id == 0) ? 0 : (id == 1 || id == 4) ? 1 : (id == 2 || id == 3) ? 2 : 3;
    float2 c = float2(corner & 1u, corner >> 1u);

    float2 p = input.rect.xy + c * input.rect.zw;
    float2 ndc = float2(p.x / viewport.x * 2.0 - 1.0, 1.0 - p.y / viewport.y * 2.0);

    VSOutput o;
    o.position = float4(ndc, 0.0, 1.0);
    o.uv = lerp(input.uv.xy, input.uv.zw, c);
    o.color = input.color;
    return o;
}
