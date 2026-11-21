// Ein Dreieck ueber den ganzen Bildschirm, ohne Vertex-Puffer (drei Vertices aus SV_VertexID). uv laeuft von (0,0)
// oben links bis (1,1) unten rechts. Fuer Nachbearbeitung im Bildraum — heute die Auswahl-Kontur (outline.frag).

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

VSOutput main(uint vertexId : SV_VertexID)
{
    float2 c = float2((vertexId << 1) & 2, vertexId & 2); // (0,0) (2,0) (0,2)
    VSOutput o;
    o.position = float4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0);
    o.uv = c;
    return o;
}
