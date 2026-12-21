// SPDX-License-Identifier: MIT
// Geometry shader for Xenos rectangle lists: three vertices per rectangle, the
// fourth is the corner opposite the vertex that is not on the longest edge.
// Vertex layout matches what XenosRecomp's vertex shaders export in WOS mode.
struct V
{
    float4 pos : SV_Position;
    float4 t0 : TEXCOORD0; float4 t1 : TEXCOORD1; float4 t2 : TEXCOORD2; float4 t3 : TEXCOORD3;
    float4 t4 : TEXCOORD4; float4 t5 : TEXCOORD5; float4 t6 : TEXCOORD6; float4 t7 : TEXCOORD7;
    float4 t8 : TEXCOORD8; float4 t9 : TEXCOORD9; float4 t10 : TEXCOORD10; float4 t11 : TEXCOORD11;
    float4 t12 : TEXCOORD12; float4 t13 : TEXCOORD13; float4 t14 : TEXCOORD14; float4 t15 : TEXCOORD15;
    float4 c0 : COLOR0; float4 c1 : COLOR1;
};

V combine(V a, V b, V c)  // a + b - c, every attribute
{
    V r;
    r.pos = a.pos + b.pos - c.pos;
    r.t0 = a.t0 + b.t0 - c.t0; r.t1 = a.t1 + b.t1 - c.t1; r.t2 = a.t2 + b.t2 - c.t2; r.t3 = a.t3 + b.t3 - c.t3;
    r.t4 = a.t4 + b.t4 - c.t4; r.t5 = a.t5 + b.t5 - c.t5; r.t6 = a.t6 + b.t6 - c.t6; r.t7 = a.t7 + b.t7 - c.t7;
    r.t8 = a.t8 + b.t8 - c.t8; r.t9 = a.t9 + b.t9 - c.t9; r.t10 = a.t10 + b.t10 - c.t10; r.t11 = a.t11 + b.t11 - c.t11;
    r.t12 = a.t12 + b.t12 - c.t12; r.t13 = a.t13 + b.t13 - c.t13; r.t14 = a.t14 + b.t14 - c.t14; r.t15 = a.t15 + b.t15 - c.t15;
    r.c0 = a.c0 + b.c0 - c.c0; r.c1 = a.c1 + b.c1 - c.c1;
    return r;
}

float edge2(V a, V b)
{
    float2 d = a.pos.xy / a.pos.w - b.pos.xy / b.pos.w;
    return dot(d, d);
}

[maxvertexcount(4)]
void main(triangle V v[3], inout TriangleStream<V> s)
{
    float e01 = edge2(v[0], v[1]), e12 = edge2(v[1], v[2]), e20 = edge2(v[2], v[0]);
    uint c = 2;  // vertex not on the diagonal
    if (e12 >= e01 && e12 >= e20) c = 0;
    else if (e20 >= e01 && e20 >= e12) c = 1;
    V a = v[(c + 1) % 3], b = v[(c + 2) % 3];
    s.Append(v[c]);
    s.Append(a);
    s.Append(b);
    s.Append(combine(a, b, v[c]));
    s.RestartStrip();
}
