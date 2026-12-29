// The baseline triangle interpolates red and green as a UV pair.
[[vk::binding(0, 1)]] Texture2D<float4> image : register(t1);
[[vk::binding(1, 1)]] SamplerState trilinear : register(s0);
[shader("fragment")]
float4 mipMain(float3 color : COLOR0) : SV_Target {
  return image.Sample(trilinear, color.xy);
}
