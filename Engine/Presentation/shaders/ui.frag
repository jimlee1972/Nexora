#version 450
#extension GL_GOOGLE_include_directive : require
#include "sprite_mask.glsl"
layout(location=0) in vec2 textureUV;
layout(location=1) in vec4 tint;
layout(location=0) out vec4 color;
layout(set=0, binding=0) uniform sampler2D atlas;
layout(push_constant) uniform Transform { vec2 scale; vec2 translate; vec4 sampleBounds; } transform;
void main() { color = tint * texture(atlas, clamp(textureUV, transform.sampleBounds.xy, transform.sampleBounds.zw)); color.a *= spriteMaskCoverage(gl_FragCoord.xy); }
