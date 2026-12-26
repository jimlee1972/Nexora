//! Stateless triangle builders. All returned slices borrow the caller's storage.
//! Resolve centers, times and radii from one simulation snapshot in gameplay.
const std = @import("std");
const nx = @import("nexora.zig");
const Vertex = nx.MeshFxVertex;
pub const Point = [3]f32;
pub const Edge = struct { left: Point, right: Point, rgba: u32 = 0xffffffff };
pub const Error = error{ InvalidGeometry, Capacity };

fn vertex(p: Point, u: f32, v: f32, color: u32) Vertex {
    return .{ .x = p[0], .y = p[1], .z = p[2], .u = u, .v = v, .rgba = color };
}

fn patch(out: []Vertex, a: Edge, b: Edge, start_u: f32, end_u: f32) void {
    out[0] = vertex(a.left, start_u, 0, a.rgba);
    out[1] = vertex(a.right, start_u, 1, a.rgba);
    out[2] = vertex(b.right, end_u, 1, b.rgba);
    if (out.len == 3) return;
    out[3] = out[0];
    out[4] = out[2];
    out[5] = vertex(b.left, end_u, 0, b.rgba);
}

fn fraction(i: usize, steps: usize) f32 {
    return @as(f32, @floatFromInt(i)) / @as(f32, @floatFromInt(steps));
}

fn capacity(out: []Vertex, steps: usize, stride: usize) Error!void {
    if (steps == 0) return error.InvalidGeometry;
    if (steps > 49152 / stride or steps > out.len / stride) return error.Capacity;
}

/// Paired edge samples allow banked or vertical trails without a camera-dependent normal.
pub fn ribbon(out: []Vertex, edges: []const Edge) Error![]Vertex {
    if (edges.len < 2) return error.InvalidGeometry;
    const n = edges.len - 1;
    try capacity(out, n, 6);
    for (edges) |e| {
        for (e.left ++ e.right) |v| if (!std.math.isFinite(v) or @abs(v) > 1e12) return error.InvalidGeometry;
    }
    for (0..n) |i| patch(out[i * 6 ..][0..6], edges[i], edges[i + 1], fraction(i, n), fraction(i + 1, n));
    return out[0 .. n * 6];
}

pub const Arc = struct {
    inner: f32,
    outer: f32,
    start: f32 = 0,
    sweep: f32 = std.math.tau,
    fold_height: f32 = 0,
    rgba: u32 = 0xffffffff,

    fn edge(self: Arc, i: usize, steps: usize) Edge {
        const angle = self.start + self.sweep * fraction(i, steps);
        const x = @cos(angle);
        const y = @sin(angle);
        const z = if (i % 2 == 1) self.fold_height else 0;
        return .{ .left = .{ x * self.inner, y * self.inner, 0 }, .right = .{ x * self.outer, y * self.outer, z }, .rgba = self.rgba };
    }

    /// A sector with alternating outer heights creates a folded blade. A full turn
    /// closes with the exact first edge, including its height and UV seam.
    pub fn write(self: Arc, out: []Vertex, steps: usize) Error![]Vertex {
        if (!(self.inner >= 0 and self.outer > self.inner and self.outer <= 1e12 and
            @abs(self.fold_height) <= 1e12 and @abs(self.start) <= 1e6 and
            @abs(self.sweep) > 0 and @abs(self.sweep) <= std.math.tau)) return error.InvalidGeometry;
        const stride: usize = if (self.inner == 0) 3 else 6;
        try capacity(out, steps, stride);
        if (@abs(self.sweep) >= std.math.pi * @as(f32, @floatFromInt(steps))) return error.InvalidGeometry;
        const first = self.edge(0, steps);
        var prev = first;
        var used: usize = 0;
        for (1..steps + 1) |i| {
            const next = if (i == steps and @abs(self.sweep) == std.math.tau) first else self.edge(i, steps);
            patch(out[used..][0..stride], prev, next, fraction(i - 1, steps), fraction(i, steps));
            used += stride;
            prev = next;
        }
        return out[0..used];
    }
};

/// Local X flip followed by a world Z turn. Angles are radians.
pub fn orientation(turn: f32, flip: f32) [4]f32 {
    const c = @cos(turn * 0.5);
    const s = @sin(turn * 0.5);
    const x = @sin(flip * 0.5);
    const w = @cos(flip * 0.5);
    return .{ c * x, s * x, s * w, c * w };
}

pub const Region = struct {
    high: u64,
    low: u64,
    id: u32,

    pub fn draw(self: Region, vertices: []const Vertex, anchor_y: f32) Error!nx.MeshFxDraw {
        if (vertices.len > 49152) return error.Capacity;
        if (vertices.len == 0 or vertices.len % 3 != 0 or self.id == 0 or (self.high == 0 and self.low == 0) or !std.math.isFinite(anchor_y)) return error.InvalidGeometry;
        return .{ .atlas_high = self.high, .atlas_low = self.low, .region = self.id, .sort_y = anchor_y, .vertices = vertices.ptr, .vertex_count = @intCast(vertices.len) };
    }
};

/// Standalone integration fixture. Gameplay owns all positions, including the
/// centers of returning or split projectiles. Paused snapshots produce identical
/// geometry. No contact test or clock is hidden inside this function.
pub const Snapshot = struct {
    pub const Blade = struct { center: Point, turn: f32, flip: f32 };
    impact: Point,
    radius: f32,
    blades: []const Blade,
    trail: []const Edge = &.{},
    reduced: bool = false,
    glow: bool = false,

    pub fn submit(self: Snapshot, api: nx.MeshFxInstanceApi, warning: Region, blade: Region) Error!bool {
        if (self.blades.len > 8) return error.Capacity;
        var draws: [10]nx.MeshFxInstance = undefined;
        var ring: [32 * 6]Vertex = undefined;
        var folded: [12 * 6]Vertex = undefined;
        var streak: [32 * 6]Vertex = undefined;
        const boundary = try (Arc{ .inner = self.radius * 0.93, .outer = self.radius, .rgba = 0xccffffff }).write(&ring, 32);
        draws[0] = .{ .draw = try warning.draw(boundary, self.impact[1]), .translation = self.impact, .flags = nx.MeshFxInstance.unlit };
        draws[0].draw.order = -1;
        var count: usize = 1;
        const local = try (Arc{ .inner = 0.1, .outer = 1, .start = -0.9, .sweep = 1.8, .fold_height = 0.18 }).write(&folded, if (self.reduced) 4 else 12);
        for (self.blades) |shape| {
            draws[count] = .{
                .draw = try blade.draw(local, shape.center[1]),
                .translation = shape.center,
                .rotation = orientation(shape.turn, shape.flip),
                .light = .{ 0.3, -0.5, 1 },
            };
            if (self.glow and !self.reduced) draws[count].emission = .{ 0.15, 0.55, 1, 1.2 };
            count += 1;
        }
        if (!self.reduced and self.trail.len >= 2) {
            const strip = try ribbon(&streak, self.trail);
            draws[count] = .{ .draw = try blade.draw(strip, self.impact[1]), .flags = nx.MeshFxInstance.unlit };
            count += 1;
        }
        return api.replace(draws[0..count]);
    }
};

/// Calibration sequence in world units. Feed normalized simulation time [0, 1].
/// The two paths leave the center, circle the warning ring and return to it.
pub const Calibration = struct {
    blades: [2]Snapshot.Blade = undefined,
    trail: [9]Edge = undefined,

    fn position(origin: Point, radius: f32, phase: f32, side: f32) Point {
        const extent = radius * @min(1.0, 4 * phase, 4 * (1 - phase));
        const turn = side * std.math.tau * phase;
        return .{ origin[0] + extent * @cos(turn), origin[1] + extent * @sin(turn), origin[2] };
    }

    /// The returned snapshot borrows this scratch object until the next sample.
    pub fn sample(self: *Calibration, origin: Point, radius: f32, phase: f32) Error!Snapshot {
        if (!(phase >= 0 and phase <= 1 and radius > 0 and radius <= 1e6)) return error.InvalidGeometry;
        for (origin) |v| if (!std.math.isFinite(v) or @abs(v) > 1e11) return error.InvalidGeometry;
        const spin = std.math.tau * phase;
        for (&self.blades, 0..) |*shape, i| {
            const side: f32 = if (i == 0) 1 else -1;
            shape.* = .{ .center = position(origin, radius, phase, side), .turn = side * spin * 3, .flip = spin };
        }
        for (&self.trail, 0..) |*edge_sample, i| {
            const t = fraction(i, self.trail.len - 1);
            const p = position(origin, radius, @max(0, phase - (1 - t) * 0.12), 1);
            edge_sample.* = .{
                .left = p,
                .right = .{ p[0], p[1], p[2] + 0.28 * t },
                .rgba = 0x00ffffff | (@as(u32, @intFromFloat(192 * t)) << 24),
            };
        }
        return .{ .impact = origin, .radius = radius, .blades = &self.blades, .trail = &self.trail };
    }
};
