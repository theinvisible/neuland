// 3D-Renderpfad (--render3d, Devlog 052): facettierte Schattierung fuer Gelaende, Gebaeude und Einheiten.
// Die Normale kommt aus den Bildschirm-Ableitungen der Weltposition (eine je Dreieck -> Low-Poly-Look ohne
// doppelte Ecken) und wird zum Betrachter gedreht — damit ist die Umlaufrichtung der Dreiecke egal und das
// Ergebnis auf allen Backends gleich, egal wie herum deren Framebuffer steht.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

cbuffer Light : register(b0, space3)
{
    float3 camPos;    float time;      // time in Sekunden, umlaufend (Periode 20*pi)
    float3 sunDir;    float fogStart;  // sunDir zeigt *zur* Sonne, normiert
    float3 fogColor;  float fogEnd;
    float3 waterDeep; float waterY;    // Farbe tiefen Wassers, Hoehe der Wasserebene
};

struct PSInput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target
{
    float3 toEye = camPos - input.wpos;
    float3 n = normalize(cross(ddx(input.wpos), ddy(input.wpos)));
    if (dot(n, toEye) < 0.0) n = -n;

    // Unter Wasser zaehlt die Facette nicht mehr: der Meeresboden soll als ruhiger Verlauf durchscheinen,
    // nicht als Dreiecksmuster. Die Normale kippt mit der Tiefe nach oben.
    float depth = waterY - input.wpos.y; // > 0: unter der Wasserlinie
    n = normalize(lerp(n, float3(0.0, 1.0, 0.0), saturate(depth * 14.0)));

    // Sonne + Himmelslicht von oben + Gegenlicht vom Boden: genug, damit jede Dachflaeche und jede Wand
    // einen eigenen Ton bekommt, ohne dass Schatten gerechnet werden.
    float sun = saturate(dot(n, sunDir));
    float sky = n.y * 0.5 + 0.5;
    float3 light = float3(1.00, 0.95, 0.86) * (sun * 0.70) + lerp(float3(0.30, 0.29, 0.33), float3(0.46, 0.50, 0.56), sky);
    float3 c = input.color.rgb * light;

    // Waende und Baeume werden zum Boden hin dunkler — ein billiger Ersatz fuer Kontaktschatten, der die Koerper
    // auf dem Gelaende verankert. Flaechen, die nach oben zeigen (Boden, Daecher), bleiben unberuehrt.
    c *= lerp(lerp(0.70, 1.0, saturate(input.wpos.y * 2.4)), 1.0, saturate(n.y * 1.6));

    if (depth > 0.0)
    {
        // Wasser schluckt Licht mit der Tiefe: flach scheint der Sand durch, tief bleibt nur die Wasserfarbe.
        c = lerp(c, waterDeep, 1.0 - exp(-depth * 4.5));
        // Schaumsaum direkt an der Wasserlinie, leicht atmend (Frequenz 1.9 laeuft in 20*pi rund).
        float edge = 0.030 + 0.012 * sin(time * 1.9 + (input.wpos.x + input.wpos.z) * 3.1);
        c = lerp(c, float3(0.93, 0.96, 1.0), (1.0 - smoothstep(0.0, edge, depth)) * 0.85);
    }

    float fog = saturate((length(toEye) - fogStart) / max(fogEnd - fogStart, 1e-3)) * 0.55;
    c = lerp(c, fogColor, fog);
    return float4(c, input.color.a);
}
