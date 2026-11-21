// 3D-Renderpfad (--render3d, Devlog 052): Wasseroberflaeche — eine duenne, halbtransparente Ebene ueber dem
// Meeresboden des Gelaendenetzes. Tiefenverlauf und Schaumsaum rechnet mesh.frag am Boden selbst (er kennt seine
// Tiefe, diese Ebene nicht); hier kommen nur weltfeste Wellen, Glanz zur Sonne und ein flacher Blickwinkel dazu,
// der das Wasser deckender macht.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2) Schattenkarte
//   Fragment-Uniforms: register(b0, space3)

#include "scene.hlsli"
#include "shadow.hlsli"

struct PSInput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target
{
    float3 toEye = camPos - input.wpos;
    float dist = length(toEye);
    float3 v = toEye / dist;

    // Zwei gegenlaeufige Wellenzuege kippen die Normale leicht; Amplitude klein, sonst flimmert es in der Ferne.
    float2 p = input.wpos.xz;
    float w1 = sin(p.x * 1.7 + p.y * 0.9 + time * 1.3);
    float w2 = sin(p.x * -0.8 + p.y * 2.1 - time * 1.7);
    float w3 = sin((p.x + p.y) * 4.3 + time * 2.4);
    float3 n = normalize(float3((w1 + w3 * 0.5) * 0.06, 1.0, (w2 + w3 * 0.5) * 0.06));

    float fresnel = pow(1.0 - saturate(dot(n, v)), 3.0);
    float3 h = normalize(sunDir + v);
    float spec = pow(saturate(dot(n, h)), 90.0);

    // Im Schatten (Schiff, Anleger, Ufergebaeude) spiegelt das Wasser weniger Himmel und keine Sonne; den Schatten
    // selbst traegt der Meeresboden darunter (mesh.frag), hier wird die Flaeche nur etwas dunkler und dichter.
    float lit = sunVisibility(input.wpos, float3(0.0, 1.0, 0.0), dist);
    spec *= lit;
    float3 c = input.color.rgb * (0.82 + 0.10 * (w1 + w2) * 0.5) * lerp(0.62, 1.0, lit);
    c = lerp(c, float3(0.62, 0.74, 0.84), fresnel * 0.55 * lerp(0.6, 1.0, lit)) + spec * 0.55;
    float a = saturate(input.color.a + fresnel * 0.30 + spec * 0.4 + (1.0 - lit) * 0.16);

    float fog = saturate((dist - fogStart) / max(fogEnd - fogStart, 1e-3)) * 0.55;
    c = lerp(c, fogColor, fog);
    return float4(c, a);
}
