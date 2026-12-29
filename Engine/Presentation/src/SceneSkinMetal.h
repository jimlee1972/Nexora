#pragma once
namespace Nexora::Presentation::detail {
// SceneVertex is tightly packed (twelve floats). The command buffer orders
// this write before all shadow, reflection, PBR and ordinary vertex fetches.
inline constexpr char skinMetal[] = R"MSL(
#include <metal_stdlib>
using namespace metal;
struct Influence { uint4 joints; float4 weights; };
struct Joint { float4x4 transform; float4x4 inverseTransform; };
kernel void skinVertices(device float *vertices [[buffer(0)]],
                         device const Influence *inputs [[buffer(1)]],
                         device const Joint *joints [[buffer(2)]],
                         constant uint &count [[buffer(3)]],
                         uint i [[thread_position_in_grid]]) {
  if (i >= count) return;
  Influence input = inputs[i];
  if (!any(input.weights > 0.0f)) return;
  device float *v = vertices + i * 12;
  float3 p(v[0],v[1],v[2]), n(v[3],v[4],v[5]), t(v[8],v[9],v[10]);
  float3 position(0), normal(0), tangent(0), bitangent(0);
  for (uint k=0; k<4; ++k) {
    float w = input.weights[k];
    if (w == 0.0f) continue;
    Joint joint = joints[input.joints[k]];
    position += w * (joint.transform * float4(p,1)).xyz;
    normal += w * (float4(n,0) * joint.inverseTransform).xyz;
    tangent += w * (joint.transform * float4(t,0)).xyz;
    bitangent += w * (joint.transform * float4(cross(n,t),0)).xyz;
  }
  normal = normalize(dot(normal,normal) < 1e-24f ? n : normal);
  tangent -= normal * dot(normal,tangent);
  if (dot(tangent,tangent) < 1e-24f)
    tangent = cross(normal, abs(normal.x)<0.8f ? float3(1,0,0) : float3(0,1,0));
  tangent = normalize(tangent);
  v[0]=position.x; v[1]=position.y; v[2]=position.z;
  v[3]=normal.x; v[4]=normal.y; v[5]=normal.z;
  v[8]=tangent.x; v[9]=tangent.y; v[10]=tangent.z;
  if (dot(cross(normal,tangent),bitangent)<0.0f) v[11]=-v[11];
}
)MSL";
} // namespace Nexora::Presentation::detail
