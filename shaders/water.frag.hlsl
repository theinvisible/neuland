// Wasser-Fragment (M9): Atlas (premultiplied) * Tint, dazu weltfeste Wellen aus SV_Position.
// Welt-Pixel = (Framebuffer-Pixel - Kamera-Ursprung) / Scale — stetig ueber Tile-Grenzen, fest zur Welt.
// Keine UV-Verschiebung: die Raute hat transparente Ecken, verschobene UVs wuerden Naehte oeffnen.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2)   (SPIR-V: set 2, binding 0)
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

Texture2D    atlasTex : register(t0, space2);
SamplerState atlasSmp : register(s0, space2);

cbuffer Water : register(b0, space3)
{
    float2 origin; // Kamera-Ursprung in Framebuffer-Pixeln (gfx::Camera::origin)
    float  time;   // Sekunden in [0, 16)
    float  scale;  // Welt-Pixel -> Framebuffer-Pixel
};

struct PSInput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

static const float kW = 6.2831853 / 16.0; // alle Frequenzen sind Vielfache -> Wrap bei 16 s nahtlos

float4 main(PSInput input) : SV_Target
{
    float4 tex = atlasTex.Sample(atlasSmp, input.uv) * input.color;
    float2 wp = (input.position.xy - origin) / max(scale, 0.001);
    // Wellen entlang der beiden Rauten-Diagonalen (Iso 2:1) + langsame Grunddrift
    float a = sin(dot(wp, float2( 0.5, 1.0)) * 0.09 + time * 3.0 * kW);
    float b = sin(dot(wp, float2(-0.5, 1.0)) * 0.13 - time * 2.0 * kW);
    float c = sin(wp.x * 0.02 + wp.y * 0.05 + time * kW);
    float wave = (a + b) * 0.5 + c * 0.25;                       // ~[-1.25, 1.25]
    float glint = pow(saturate(wave - 0.9), 2.0) * 0.35 * tex.a;  // Glanz nur innerhalb der Raute (Alpha 0 in den Ecken)
    return float4(tex.rgb * (1.0 + 0.10 * wave) + glint, tex.a);
}
