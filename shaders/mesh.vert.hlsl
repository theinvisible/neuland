// 3D scene (Devlog 052): vertex = world position + colour + material, one matrix.
// No normal in the vertex — mesh.frag derives it from the derivatives of the world position.
// The same shader draws the shadow map: then viewProj is the matrix of the sun (fragment: depth.frag).
//
// Resource layout by the convention of SDL_GPU:
//   Vertex-Uniforms: register(b0, space1)   (SPIR-V: set 1, binding 0)

cbuffer Scene : register(b0, space1)
{
    float4x4 viewProj; // column by column, clip = viewProj * world (gfx/math3d.h)
    float4   anim;     // x = time in seconds (period 20*pi)
};

struct VSInput
{
    [[vk::location(0)]] float3 pos   : TEXCOORD0; // world: x = tile x, y = height, z = tile y
    [[vk::location(1)]] float4 color : TEXCOORD1; // RGBA, UBYTE4_NORM, not premultiplied
    [[vk::location(2)]] float4 mat   : TEXCOORD2; // Material, UBYTE4_NORM (gfx/mesh_builder.h: matLayer/matSplat)
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
    float3 tpos     : TEXCOORD2; // point the texture hangs on: here the world position
    float4 mat      : TEXCOORD3;
};

VSOutput main(VSInput input)
{
    VSOutput o;
    float3 pos = input.pos;
    // Water plants sway in the current (gfx::matSway): the higher above the foot, the further. (0.9 and 1.4 repeat in 20*pi.)
    if (input.mat.a * 255.0 > 2.5 && input.mat.b > 0.0)
    {
        float h = input.mat.b * 0.4; // kSwayReach
        float2 wave = float2(sin(anim.x * 0.9 + pos.x * 1.3 + pos.z * 0.7), sin(anim.x * 1.4 + pos.z * 1.9 - pos.x * 0.8));
        pos.xz += h * (float2(0.28, 0.16) * wave.x + float2(-0.06, 0.10) * wave.y);
    }
    o.position = mul(viewProj, float4(pos, 1.0));
    o.wpos = pos;
    o.color = input.color;
    o.tpos = input.pos;
    o.mat = input.mat;
    return o;
}
