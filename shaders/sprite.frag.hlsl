// Sprite-Fragment: Atlas-Textur (premultiplied Alpha) * Tint.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2)   (SPIR-V: set 2, binding 0)

Texture2D    atlasTex : register(t0, space2);
SamplerState atlasSmp : register(s0, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target
{
    // Textur ist premultiplied; Tint (straight alpha) multipliziert alle Kanaele.
    return atlasTex.Sample(atlasSmp, input.uv) * input.color;
}
