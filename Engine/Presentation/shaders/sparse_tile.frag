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
    uvec4 grid;
} probe;

#ifdef NEXORA_TILE_MAP
layout(set=3,binding=0,std430) buffer TileHits { uint words[]; } hits;

void markTile(uint level, uint columns, uvec2 tile) {
    // The map variant reuses rectangle.x for the atlas/role slot.
    uint bit = (uint(probe.rectangle.x) * 3u + level) * 4096u + tile.y * columns + tile.x;
    atomicOr(hits.words[bit >> 5u], 1u << (bit & 31u));
}

void markLevel(uint level, vec2 uv, bool nearest) {
    if (level >= 3u) return;
    uvec2 size = max(probe.grid.xy >> level, uvec2(1));
    uint columns = (size.x + probe.grid.z - 1u) / probe.grid.z;
    vec2 p = clamp(uv * vec2(size) - (nearest ? 0.0 : 0.5), vec2(0), vec2(size) - 1.0);
    uvec2 a = uvec2(floor(p)) / probe.grid.zw;
    uvec2 b = nearest ? a : uvec2(ceil(p)) / probe.grid.zw;
    markTile(level, columns, a);
    if (a.x != b.x) markTile(level, columns, uvec2(b.x, a.y));
    if (a.y != b.y) markTile(level, columns, uvec2(a.x, b.y));
    if (all(notEqual(a, b))) markTile(level, columns, b);
}
#endif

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
#ifdef NEXORA_TILE_MAP
    markLevel(uint(low), uv, nearest);
    if (high != low) markLevel(uint(high), uv, nearest);
#else
    vec2 texel = clamp(uv * probe.extent.xy - (nearest ? 0.0 : 0.5),
                       vec2(0.0), probe.extent.xy - 1.0);
    vec2 first = floor(texel);
    vec2 last = nearest ? first : ceil(texel);
    if (probe.extent.z < low || probe.extent.z > high ||
        any(lessThan(last, probe.rectangle.xy)) ||
        any(greaterThanEqual(first, probe.rectangle.zw)))
        discard;
#endif
}
