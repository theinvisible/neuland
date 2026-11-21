// Kontur-Maske (Devlog 055): schreibt Alpha 1, wo ein markiertes Modell liegt. Was unter `waterY` liegt, zaehlt
// nicht — der Aufrufer setzt dort die Hoehe ein, unter der das Modell ohnehin nicht zu sehen ist (der im Boden
// steckende Sockel eines Gebaeudes, der Kiel eines Schiffs unter der Wasserlinie). Die Maske hat keinen Tiefentest;
// ohne diesen Schnitt liefe der Ring unten um den vergrabenen Teil herum statt um die sichtbare Form.

#include "scene.hlsli"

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
