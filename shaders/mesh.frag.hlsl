// 3D-Szene (Devlog 052): facettierte Schattierung fuer Gelaende, Gebaeude und Einheiten.
// Die Normale kommt aus den Bildschirm-Ableitungen der Weltposition (eine je Dreieck -> Low-Poly-Look ohne
// doppelte Ecken) und wird zum Betrachter gedreht — damit ist die Umlaufrichtung der Dreiecke egal und das
// Ergebnis auf allen Backends gleich, egal wie herum deren Framebuffer steht.
// Seit Devlog 056 dazu der Schatten der Sonne (shadow.hlsli) und Texturen: Graustufen-Kacheln, die die Farbe der
// Flaeche modulieren. Auch sie brauchen keine Koordinaten im Vertex — die Lage ergibt sich aus Punkt und Normale.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2) Schattenkarte, register(t1/s1, space2) Texturschichten
//   Fragment-Uniforms: register(b0, space3)

#include "scene.hlsli"
#include "shadow.hlsli"

Texture2DArray<float> matTex : register(t1, space2); // Schicht 0 = neutral, sonst ein Material aus models.json
SamplerState          matSmp : register(s1, space2);

struct PSInput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
    float3 tpos     : TEXCOORD2; // Punkt, an dem die Textur haengt (Welt- bzw. Modellkoordinaten)
    float4 mat      : TEXCOORD3; // gfx/mesh_builder.h: a = Art (0 Flaeche, 1 Bodenebene, 2 Gelaende, 3 Achsen)
};

// Abweichung einer Schicht von ihrer Mitte, schon mit ihrer Staerke: -s .. +s. Die Ableitungen kommen von aussen,
// damit der Aufruf in einer Verzweigung stehen darf.
float layerAt(float layer, float2 uv, float2 dx, float2 dy)
{
    float4 info = layerInfo[(int)layer];
    float t = matTex.SampleGrad(matSmp, float3(uv * info.xy, layer), dx * info.xy, dy * info.xy);
    return (t - 0.5) * 2.0 * info.z;
}

float4 main(PSInput input) : SV_Target
{
    float3 toEye = camPos - input.wpos;
    float3 nRaw = cross(ddx(input.wpos), ddy(input.wpos));
    float side = dot(nRaw, toEye) < 0.0 ? -1.0 : 1.0;
    float3 n = normalize(nRaw) * side;

    // --- Textur ---------------------------------------------------------------------------------------------------
    // Normale im Raum der Textur (bei Modellen: Modellkoordinaten), gleich herum gedreht wie die der Welt.
    float3 p = input.tpos;
    float3 tRaw = cross(ddx(p), ddy(p));
    float tLen = dot(tRaw, tRaw);
    float3 nt = tLen > 0.0 ? tRaw * (side / sqrt(tLen)) : float3(0.0, 1.0, 0.0);
    float3 an = abs(nt);
    float kind = floor(input.mat.a * 255.0 + 0.5);
    float tone = 0.0;
    if (kind > 1.5 && kind < 2.5)
    {
        // Gelaende: vier Schichten in der Bodenebene, gewichtet aus den Ecken der Kachel.
        float2 uv = p.xz, dx = ddx(uv), dy = ddy(uv);
        float3 w = input.mat.rgb;
        float w0 = saturate(1.0 - w.r - w.g - w.b);
        if (w0 > 0.004)  tone += w0  * layerAt(1.0, uv, dx, dy);
        if (w.r > 0.004) tone += w.r * layerAt(2.0, uv, dx, dy);
        if (w.g > 0.004) tone += w.g * layerAt(3.0, uv, dx, dy);
        if (w.b > 0.004) tone += w.b * layerAt(4.0, uv, dx, dy);
        // Steile Flanken: von oben gesehen waere die Textur dort langgezogen. Fels von der Seite, je nachdem, wohin
        // die Wand schaut — als Mischung, damit an der 45-Grad-Grenze nichts springt.
        float steep = 1.0 - smoothstep(0.50, 0.78, an.y);
        if (steep > 0.004)
        {
            float2 ua = p.zy, ub = p.xy;
            float k = smoothstep(0.35, 0.65, an.x / max(an.x + an.z, 1e-5));
            float rock = lerp(layerAt(3.0, ub, ddx(ub), ddy(ub)), layerAt(3.0, ua, ddx(ua), ddy(ua)), k);
            tone = lerp(tone, rock, steep);
        }
    }
    else
    {
        float2 uv = p.xz;
        if (kind < 0.5)
        {
            // In der Flaeche: u waagerecht, v die Wand bzw. das Dach hinauf. Waagerechte Flaechen bleiben bei (x, z).
            if (an.y < 0.99)
            {
                float3 tu = normalize(float3(nt.z, 0.0, -nt.x));
                uv = float2(dot(p, tu), dot(p, cross(nt, tu)));
            }
        }
        else if (kind > 2.5)
        {
            // Entlang der Achse, zu der die Flaeche am ehesten schaut — auch weit vom Ursprung noch ruhig (Baeume im
            // Gelaendenetz stehen in Weltkoordinaten).
            if (an.y < 0.7) uv = an.x > an.z ? p.zy : p.xy;
        }
        if (input.mat.g > 0.5) uv = uv.yx; // quer gelegt (Brueckenbohlen)
        tone = layerAt(floor(input.mat.r * 255.0 + 0.5), uv, ddx(uv), ddy(uv));
    }
    float3 albedo = input.color.rgb * max(1.0 + tone * detailOn, 0.0);
    float terrain = (kind > 1.5 && kind < 2.5) ? 1.0 : 0.0; // der Boden selbst (nicht Strassen, Baeume, Modelle)

    // --- Licht ----------------------------------------------------------------------------------------------------
    // Unter Wasser zaehlt die Facette nicht mehr: der Meeresboden soll als ruhiger Verlauf durchscheinen,
    // nicht als Dreiecksmuster. Die Normale kippt mit der Tiefe nach oben.
    float depth = waterY - input.wpos.y; // > 0: unter der Wasserlinie
    // Der Strand (Boden unter Null, Devlog 058) ist fein vernetzt, damit die Uferlinie rund laeuft — seine kleinen
    // Facetten sollen aber nicht einzeln aufleuchten: auch dort kippt die Normale weitgehend nach oben.
    float beach = terrain * saturate(-input.wpos.y * 50.0);
    // (Nur der Boden selbst: Korallen und Ruempfe behalten unter Wasser ihre Form.)
    n = normalize(lerp(n, float3(0.0, 1.0, 0.0), max(terrain * saturate(depth * 14.0), beach * 0.85)));
    // Nasser Sand: ein dunklerer Saum knapp ueber der Wasserlinie.
    albedo *= 1.0 - 0.20 * terrain * (1.0 - smoothstep(0.0, 0.045, -depth)) * step(depth, 0.0);

    // Sonne (nur, wo kein Schatten liegt) + Himmelslicht von oben + Gegenlicht vom Boden.
    float dist = length(toEye);
    float sun = saturate(dot(n, sunDir)) * sunVisibility(input.wpos, n, dist);
    float3 light = sunColor * sun + lerp(groundColor, skyColor, n.y * 0.5 + 0.5);
    float3 c = albedo * light;

    // Waende und Baeume werden zum Boden hin dunkler — der Kontaktschatten, den die Schattenkarte nicht aufloest.
    // Flaechen, die nach oben zeigen (Boden, Daecher), bleiben unberuehrt.
    c *= lerp(lerp(0.76, 1.0, saturate(input.wpos.y * 2.4)), 1.0, saturate(n.y * 1.6));

    if (depth > 0.0)
    {
        // Caustics (Devlog 077): the waves gather the sunlight into a net of bright lines that wanders over the ground. Two nets
        // at an angle; only where both are bright does a line show. Gone where its lines would be thinner than a few pixels.
        float2 q = input.wpos.xz * 7.0;
        q += 0.9 * sin(q.yx * 0.43 + float2(time * 0.5, -time * 0.4));
        float net1 = 1.0 - abs(sin(q.x + 0.35 * q.y + time * 0.6) + sin(q.y * 0.9 - 0.3 * q.x - time * 0.5)) * 0.5;
        float net2 = 1.0 - abs(sin(q.x * 0.7 - 0.8 * q.y - time * 0.4) + sin(q.x * 0.8 + q.y * 0.6 + time * 0.7)) * 0.5;
        float caustic = pow(saturate(net1 * net2), 5.0) * saturate(1.4 - fwidth(q.x) - fwidth(q.y));
        c += albedo * sunColor * sun * caustic * 0.75 * smoothstep(0.03, 0.12, depth) * saturate(n.y);
        // Water scatters light to all sides: walls down there are brighter than in the air, not darker.
        c *= 1.0 + (1.0 - terrain) * lerp(0.95, 0.25, saturate(n.y * 1.6)) * smoothstep(0.0, 0.06, depth);
        // Water swallows light with the depth, red first: the shallows are clear and turquoise, below them only the colour of the
        // water is left. The curve is flat at the start, so that what grows on the ground there can be seen (Devlog 077).
        c *= exp(-depth * float3(lerp(0.7, 1.8, terrain), 0.12, 0.10)); // things keep more of their colour than the sand
        c = lerp(c, waterDeep, 1.0 - exp(-pow(depth * 2.0, 2.7)));
        // Schaumsaum direkt an der Wasserlinie, leicht atmend (Frequenz 1.9 laeuft in 20*pi rund).
        float edge = 0.030 + 0.012 * sin(time * 1.9 + (input.wpos.x + input.wpos.z) * 3.1);
        float foam = (1.0 - smoothstep(0.0, edge, depth)) * 0.85;
        // Brandung: Schaumbaender, die im Flachen auf das Ufer zulaufen. Die Phase waechst mit Tiefe und Zeit — ein
        // Kamm wandert also zu kleinerer Tiefe. Entlang der Kueste versetzt, damit keine geschlossenen Ringe entstehen.
        // (Frequenzen 1.3 und 0.4 laufen in 20*pi rund.)
        float along = sin(input.wpos.x * 1.7 + input.wpos.z * 1.3) + sin(input.wpos.x * 0.6 - input.wpos.z * 0.9 + time * 0.4);
        float surf = smoothstep(0.55, 1.0, sin(depth * 52.0 + time * 1.3 + along * 1.4));
        surf *= smoothstep(0.02, 0.05, depth) * (1.0 - smoothstep(0.10, 0.20, depth));
        c = lerp(c, float3(0.93, 0.96, 1.0), max(foam, surf * 0.38 * terrain));
    }

    float fog = saturate((dist - fogStart) / max(fogEnd - fogStart, 1e-3)) * 0.55;
    c = lerp(c, fogColor, fog);
    return float4(c, input.color.a);
}
