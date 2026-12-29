#pragma once
namespace Nexora::Presentation::detail {
inline constexpr char skinHlsl[] = R"HLSL(
ByteAddressBuffer vertices : register(t0);
ByteAddressBuffer inputs : register(t1);
ByteAddressBuffer palette : register(t2);
RWByteAddressBuffer result : register(u0);
cbuffer Parameters : register(b0) { uint count; };
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
  uint i = tid.x;
  if (i >= count) return;
  uint base = i*48;
  uint4 joints = inputs.Load4(i*32);
  float4 weights = asfloat(inputs.Load4(i*32+16));
  if (!any(weights>0.0f)) {
    result.Store4(base,vertices.Load4(base));
    result.Store4(base+16,vertices.Load4(base+16));
    result.Store4(base+32,vertices.Load4(base+32));
    return;
  }
  float3 p=asfloat(vertices.Load3(base)), n=asfloat(vertices.Load3(base+12));
  float4 t=asfloat(vertices.Load4(base+32));
  float3 position=0, normal=0, tangent=0, bitangent=0;
  [unroll] for (uint k=0;k<4;++k) {
    uint offset=joints[k]*128;
    float3x3 linearPart=float3x3(asfloat(palette.Load3(offset)),asfloat(palette.Load3(offset+16)),
                                asfloat(palette.Load3(offset+32)));
    float3x3 inversePart=float3x3(asfloat(palette.Load3(offset+64)),asfloat(palette.Load3(offset+80)),
                                 asfloat(palette.Load3(offset+96)));
    position+=weights[k]*(mul(p,linearPart)+asfloat(palette.Load3(offset+48)));
    normal+=weights[k]*mul(inversePart,n);
    tangent+=weights[k]*mul(t.xyz,linearPart);
    bitangent+=weights[k]*mul(cross(n,t.xyz),linearPart);
  }
  normal=normalize(dot(normal,normal)<1e-24f?n:normal);
  tangent-=normal*dot(normal,tangent);
  if(dot(tangent,tangent)<1e-24f)
    tangent=cross(normal,abs(normal.x)<0.8f?float3(1,0,0):float3(0,1,0));
  tangent=normalize(tangent);
  result.Store3(base,asuint(position));
  result.Store3(base+12,asuint(normal));
  result.Store2(base+24,vertices.Load2(base+24));
  result.Store4(base+32,asuint(float4(tangent,dot(cross(normal,tangent),bitangent)<0?-t.w:t.w)));
}
)HLSL";
} // namespace Nexora::Presentation::detail
