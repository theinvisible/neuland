// Schatten der Sonne (Devlog 056): eine Tiefenkarte aus Sicht der Sonne, parallel projiziert ueber dem sichtbaren
// Ausschnitt. Neun Vergleiche um den Messpunkt, jeder vom Sampler aus vier Texeln gemittelt — die Kante wird weich.
// Vorher scene.hlsli einbinden.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Samplers: register(t0/s0, space2)   (SPIR-V: set 2, binding 0)

Texture2D<float>       shadowMap : register(t0, space2);
SamplerComparisonState shadowSmp : register(s0, space2);

// 1 = in der Sonne, 0 = ganz im Schatten. `n` ist die Normale der Flaeche (zum Betrachter gedreht), `dist` die
// Entfernung zum Auge.
float sunVisibility(float3 wpos, float3 n, float dist)
{
    float4 lp = mul(shadowViewProj, float4(wpos + n * shadowOffset, 1.0));
    float2 uv = float2(lp.x * 0.5 + 0.5, 0.5 - lp.y * 0.5);
    float z = saturate(lp.z - shadowBias);
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += shadowMap.SampleCmpLevelZero(shadowSmp, uv + float2(x, y) * shadowTexel, z);
    lit /= 9.0;
    // Am Rand der Karte und in der Ferne laeuft der Schatten aus, statt abzureissen.
    float2 e = abs(lp.xy);
    float gone = max(smoothstep(0.94, 1.0, max(e.x, e.y)), smoothstep(shadowFadeStart, shadowFadeEnd, dist));
    return lerp(1.0, lit, shadowStrength * (1.0 - gone));
}
