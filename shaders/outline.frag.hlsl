// Auswahl-Kontur der 3D-Szene (Devlog 055): ein Ring *ausserhalb* der Silhouette des gewaehlten Modells.
// Die Maske ist eine bildschirmgrosse Textur, in die nur die gewaehlten Instanzen gezeichnet wurden (Alpha 1, sonst 0),
// ohne Tiefentest — die Kontur umlaeuft die ganze Form, auch wo ein Baum davor steht. Hier wird fuer jeden Pixel
// geprueft, ob die Maske in der Naehe gesetzt ist, an ihm selbst aber nicht.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2)   (SPIR-V: set 2, binding 0)
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

Texture2D    maskTex : register(t0, space2);
SamplerState maskSmp : register(s0, space2);

cbuffer Outline : register(b0, space3)
{
    float4 color;  // vormultipliziert
    float2 texel;  // 1 / Bildgroesse
    float  radius; // Ringbreite in Pixeln
    float  pad0;
};

struct PSInput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

float4 main(PSInput input) : SV_Target
{
    float here = maskTex.Sample(maskSmp, input.uv).a;
    // Zwoelf Richtungen auf dem vollen und sechs auf dem halben Radius: genug, damit der Ring auch an spitzen Ecken
    // und duennen Masten geschlossen bleibt. Der lineare Sampler glaettet die harte Maskenkante.
    float near = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        float a = (float(i) + 0.5) * 0.5235988; // 30 Grad
        float2 d = float2(cos(a), sin(a)) * texel;
        near = max(near, maskTex.Sample(maskSmp, input.uv + d * radius).a);
        if ((i & 1) == 0) near = max(near, maskTex.Sample(maskSmp, input.uv + d * radius * 0.5).a);
    }
    return color * saturate(near - here);
}
