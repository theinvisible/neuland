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

    // Drei Wellenzuege kippen die Normale leicht. Zweierlei haelt sie davon ab, als Streifenmuster zu erscheinen
    // (Devlog 058): ihre Kaemme sind gebogen (die Phase wird von einer langen Welle quer dazu verschoben), und jeder
    // Zug blendet aus, sobald seine Wellenlaenge im Bild unter etwa ein Dutzend Pixel faellt — in der Ferne und bei
    // flachem Blick liegt das Meer dann ruhig da, statt zu flimmern. (0.1 laeuft in 20*pi rund.)
    float2 p = input.wpos.xz;
    float bend = sin(p.x * 0.31 - p.y * 0.27 + time * 0.1) + sin(p.x * 0.13 + p.y * 0.22 - time * 0.1);
    float ph1 = p.x * 1.7 + p.y * 0.9 + time * 1.3 + bend * 1.1;
    float ph2 = p.x * -0.8 + p.y * 2.1 - time * 1.7 - bend * 0.9;
    float ph3 = (p.x + p.y) * 4.3 + time * 2.4 + bend * 1.7;
    // Dazu die Entfernung: aus hundert Tiles Abstand sieht man keine einzelnen Wellen mehr, nur noch die Duenung.
    float nearby = saturate((110.0 - dist) / 70.0);
    float w1 = sin(ph1) * saturate(1.15 - fwidth(ph1) * 1.6) * nearby;
    float w2 = sin(ph2) * saturate(1.15 - fwidth(ph2) * 1.6) * nearby;
    float w3 = sin(ph3) * saturate(1.15 - fwidth(ph3) * 1.6) * nearby;
    float3 n = normalize(float3((w1 + w3 * 0.5) * 0.06, 1.0, (w2 + w3 * 0.5) * 0.06));
    // Lange, langsame Duenung: nur Helligkeit, damit das offene Meer keine einfarbige Flaeche ist. Drei Zuege in
    // verschiedene Richtungen, auf einem weit verbogenen Raster — zwei gerade Zuege allein gaeben ein Schachbrett,
    // das aus der Ferne als Streifen erscheint. (0.1, 0.2, 0.3 laufen in 20*pi rund.)
    float2 q = p + 11.0 * float2(sin(p.y * 0.043 + p.x * 0.017 + time * 0.1), sin(p.x * 0.051 - p.y * 0.013 - time * 0.1));
    float swell = (sin(q.x * 0.19 + q.y * 0.07 + time * 0.2) + sin(q.x * -0.06 + q.y * 0.15 - time * 0.3) + sin(q.x * 0.11 - q.y * 0.13 + time * 0.1)) / 3.0;

    float fresnel = pow(1.0 - saturate(dot(n, v)), 3.0);
    float3 h = normalize(sunDir + v);
    float spec = pow(saturate(dot(n, h)), 90.0);

    // Im Schatten (Schiff, Anleger, Ufergebaeude) spiegelt das Wasser weniger Himmel und keine Sonne; den Schatten
    // selbst traegt der Meeresboden darunter (mesh.frag), hier wird die Flaeche nur etwas dunkler und dichter.
    float lit = sunVisibility(input.wpos, float3(0.0, 1.0, 0.0), dist);
    spec *= lit;
    float3 c = input.color.rgb * (0.82 + 0.10 * (w1 + w2) * 0.5 + 0.05 * swell) * lerp(0.62, 1.0, lit);
    c = lerp(c, float3(0.62, 0.74, 0.84), fresnel * 0.55 * lerp(0.6, 1.0, lit)) + spec * 0.55;
    float a = saturate(input.color.a + fresnel * 0.30 + spec * 0.4 + (1.0 - lit) * 0.16);

    float fog = saturate((dist - fogStart) / max(fogEnd - fogStart, 1e-3)) * 0.55;
    c = lerp(c, fogColor, fog);
    return float4(c, a);
}
