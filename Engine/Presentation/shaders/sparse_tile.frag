#version 450
// Match the clamped UV and native sampler used by UI and linear world draws.
// Color writes are disabled. Only fragments referencing the probed tile survive.
layout(location=0) in vec2 textureUV;
layout(set=0,binding=0) uniform sampler2D atlas;
layout(push_constant) uniform Probe {
    vec4 transform;
    vec4 bounds;
    vec4 rectangle;
    vec4 extent;
    vec4 mapU;
    vec4 mapV;
} probe;

void main() {
    bool mask = probe.mapV.w == 2.0;
    vec2 uv = textureUV;
    if (mask)
        uv = vec2(dot(probe.mapU.xy, gl_FragCoord.xy) + probe.mapU.z,
                  dot(probe.mapV.xy, gl_FragCoord.xy) + probe.mapV.z);
    uv = clamp(uv, probe.bounds.xy, probe.bounds.zw);
    if (probe.mapV.w == 1.0)
        uv = uv * probe.mapU.xy + probe.mapU.zw;
    float lod = mask ? 0.0 : max(0.0, textureQueryLod(atlas, uv).x);
    bool nearest = probe.extent.w != 0.0;
    float low = nearest ? floor(lod + 0.5) : floor(lod);
    float high = nearest ? low : ceil(lod);
    vec2 texel = clamp(uv * probe.extent.xy - (nearest ? 0.0 : 0.5),
                       vec2(0.0), probe.extent.xy - 1.0);
    vec2 first = floor(texel);
    vec2 last = nearest ? first : ceil(texel);
    if (probe.extent.z < low || probe.extent.z > high ||
        any(lessThan(last, probe.rectangle.xy)) ||
        any(greaterThanEqual(first, probe.rectangle.zw)))
        discard;
}
