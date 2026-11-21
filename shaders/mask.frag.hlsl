// Kontur-Maske (Devlog 055): schreibt Alpha 1, wo ein markiertes Modell liegt. Was unter `waterY` liegt, zaehlt
// nicht — der Aufrufer setzt dort die Hoehe ein, unter der das Modell ohnehin nicht zu sehen ist (der im Boden
// steckende Sockel eines Gebaeudes, der Kiel eines Schiffs unter der Wasserlinie). Die Maske hat keinen Tiefentest;
// ohne diesen Schnitt liefe der Ring unten um den vergrabenen Teil herum statt um die sichtbare Form.
//
// Resource-Layout nach SDL_GPU-Konvention:
//   Fragment-Uniforms: register(b0, space3)      (SPIR-V: set 3, binding 0)

cbuffer Light : register(b0, space3)
{
    float3 camPos;    float time;
    float3 sunDir;    float fogStart;
    float3 fogColor;  float fogEnd;
    float3 waterDeep; float waterY;
};

struct PSInput
{
    float4 position : SV_Position;
    float3 wpos     : TEXCOORD0;
    float4 color    : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target
{
    clip(input.wpos.y - waterY);
    return float4(1.0, 1.0, 1.0, 1.0);
}
