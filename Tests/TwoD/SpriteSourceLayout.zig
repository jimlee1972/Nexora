const std = @import("std");
const nx = @import("nx");
const c = @import("c");
test "source wires and both optional suffixes match C without changing legacy strides" {
    inline for (.{
        .{ nx.TwoDSprite, c.NexoraTwoDSprite },
        .{ nx.TwoDInstance, c.NexoraTwoDInstance },
        .{ nx.TwoDSourceSpriteV1, c.NexoraTwoDSourceSpriteV1 },
        .{ nx.TwoDSourceInstanceV1, c.NexoraTwoDSourceInstanceV1 },
        .{ nx.TwoDSourceApiV1, c.NexoraTwoDSourceApiV1 },
        .{ nx.TwoDApiV1, c.NexoraTwoDApiV1 },
        .{ nx.TwoDRenderSettingsV1, c.NexoraTwoDRenderSettingsV1 },
        .{ nx.TwoDSortingGroupV1, c.NexoraTwoDSortingGroupV1 },
        .{ nx.TwoDRenderApiV1, c.NexoraTwoDRenderApiV1 },
        .{ nx.mask2d.Mask, c.NexoraTwoDMaskV1 },
        .{ nx.mask2d.Receiver, c.NexoraTwoDMaskReceiverV1 },
        .{ nx.MeshFxVertex, c.NexoraMeshFxVertexV1 },
        .{ nx.MeshFxDraw, c.NexoraMeshFxDrawV1 },
        .{ nx.MeshFxApi, c.NexoraMeshFxApiV1 },
        .{ nx.MeshFxInstance, c.NexoraMeshFxInstanceV1 },
        .{ nx.MeshFxInstanceApi, c.NexoraMeshFxInstanceApiV1 },
        .{ nx.mask2d.Api, c.NexoraTwoDMaskApiV1 },
        .{ nx.animator2d.Target, c.NexoraTwoDAnimatorTargetV1 },
        .{ nx.animator2d.Value, c.NexoraTwoDAnimatorValueV1 },
        .{ nx.animator2d.Playback, c.NexoraTwoDAnimatorPlaybackV1 },
        .{ nx.animator2d.State, c.NexoraTwoDAnimatorStateV1 },
        .{ nx.animator2d.Api, c.NexoraTwoDAnimatorApiV1 },
        .{ nx.physics2d.Vec2, c.NexoraPhysics2DVec2 },
        .{ nx.physics2d.Handle, c.NexoraPhysics2DHandle },
        .{ nx.physics2d.Fixture, c.NexoraPhysics2DFixtureV1 },
        .{ nx.physics2d.Body, c.NexoraPhysics2DBodyV1 },
        .{ nx.physics2d.BodyState, c.NexoraPhysics2DBodyStateV1 },
        .{ nx.physics2d.Joint, c.NexoraPhysics2DJointV1 },
        .{ nx.physics2d.JointState, c.NexoraPhysics2DJointStateV1 },
        .{ nx.physics2d.World, c.NexoraPhysics2DWorldV1 },
        .{ nx.physics2d.Query, c.NexoraPhysics2DQueryV1 },
        .{ nx.physics2d.Hit, c.NexoraPhysics2DHitV1 },
        .{ nx.physics2d.Event, c.NexoraPhysics2DEventV1 },
        .{ nx.physics2d.Owner, c.NexoraPhysics2DOwnerV1 },
        .{ nx.physics2d.Api, c.NexoraPhysics2DApiV1 },

        .{ nx.GameplayServicesApiV1, c.NexoraGameplayServicesApiV1 },
    }) |pair| {
        try std.testing.expectEqual(@sizeOf(pair[1]), @sizeOf(pair[0]));
        try std.testing.expectEqual(@alignOf(pair[1]), @alignOf(pair[0]));
        inline for (@typeInfo(pair[0]).@"struct".field_names) |field|
            try std.testing.expectEqual(@offsetOf(pair[1], field), @offsetOf(pair[0], field));
    }
    try std.testing.expectEqual(@as(usize, 64), @sizeOf(nx.TwoDSprite));
    try std.testing.expectEqual(@as(usize, 144), @sizeOf(nx.TwoDInstance));
    try std.testing.expectEqual(@offsetOf(c.NexoraTwoDApiV1, "get_source_api"), nx.twod_v1_base_size);
}
fn getSources(_: ?*anyopaque, api: *nx.TwoDSourceApiV1) callconv(.c) i32 {
    api.* = .{ .set_sprite = set, .get_sprite = get, .create_instances = create, .read_instances = read, .write_instances = write };
    return 0;
}
fn set(_: ?*anyopaque, _: u64, _: ?*const nx.TwoDSourceSpriteV1) callconv(.c) i32 {
    return 0;
}
fn get(_: ?*anyopaque, _: u64, _: *nx.TwoDSourceSpriteV1) callconv(.c) i32 {
    return 0;
}
fn create(_: ?*anyopaque, _: ?[*]const nx.TwoDSourceInstanceV1, _: u32, _: ?[*]nx.TwoDInstanceHandle) callconv(.c) i32 {
    return 0;
}
fn read(_: ?*anyopaque, _: ?[*]const nx.TwoDInstanceHandle, _: u32, _: ?[*]nx.TwoDSourceInstanceV1) callconv(.c) i32 {
    return 0;
}
fn write(_: ?*anyopaque, _: ?[*]const nx.TwoDInstanceHandle, _: u32, _: ?[*]const nx.TwoDSourceInstanceV1) callconv(.c) i32 {
    return 0;
}
fn getContent(_: ?*anyopaque, api: *nx.content.SpriteApi) callconv(.c) i32 {
    api.* = .{ .register_sprite_source = register };
    return 0;
}
fn register(_: ?*anyopaque, _: ?*const anyopaque, _: u64, high: *u64, low: *u64) callconv(.c) i32 {
    high.* = 11;
    low.* = 12;
    return 0;
}
test "old prefixes never read optional getters and missing capabilities stay absent" {
    var legacy = nx.TwoDApiV1{ .struct_size = nx.twod_v1_base_size, .get_source_api = getSources };
    try std.testing.expect(nx.getTwoDSources(legacy) == null);
    legacy.struct_size = @sizeOf(nx.TwoDApiV1);
    try std.testing.expect((nx.getTwoDSources(legacy) orelse return error.MissingSourceApi).valid());
    legacy.abi_version = 2;
    try std.testing.expect(nx.getTwoDSources(legacy) == null);
    try std.testing.expect(nx.getTwoDSources(.{}) == null);
    var services = nx.GameplayServicesApiV1{ .struct_size = @offsetOf(nx.GameplayServicesApiV1, "get_sprite_content_api"), .get_sprite_content_api = getContent };
    try std.testing.expect(nx.getSpriteContent(services) == null);
    services.struct_size = @sizeOf(nx.GameplayServicesApiV1);
    const content = nx.getSpriteContent(services) orelse return error.MissingContent;
    var high: u64 = 0;
    var low: u64 = 0;
    try std.testing.expectEqual(@as(i32, 0), content.registerSpriteSource("source", &high, &low));
    try std.testing.expectEqual(@as(u64, 11), high);
    try std.testing.expectEqual(@as(u64, 12), low);
    services.abi_version = 2;
    try std.testing.expect(nx.getSpriteContent(services) == null);
    try std.testing.expect(nx.getSpriteContent(.{}) == null);
}

fn forbiddenExtension(_: ?*anyopaque, _: u64, _: u32, _: ?*anyopaque, _: u32) callconv(.c) i32 {
    @panic("old prefix read appended callback");
}
test "render helper guards both older prefixes before reading optional registry" {
    inline for (.{ nx.twod_v1_base_size, nx.twod_v1_source_size }) |prefix| {
        const legacy = nx.TwoDApiV1{ .struct_size = prefix, .get_extension_api = forbiddenExtension };
        try std.testing.expect(nx.getTwoDRender(legacy) == null);
        try std.testing.expect(nx.getPhysics2D(legacy) == null);
        try std.testing.expect(nx.getMeshFxInstances(legacy) == null);
        try std.testing.expect(nx.getMeshFx(legacy) == null);
        try std.testing.expect(nx.getMeshFxSharedDepth(legacy) == null);
    }
    try std.testing.expect(nx.getTwoDRender(.{}) == null);
    try std.testing.expectEqual(@as(usize, 24), @sizeOf(nx.TwoDRenderSettingsV1));
    try std.testing.expectEqual(@as(usize, 16), @sizeOf(nx.TwoDSortingGroupV1));
}

fn recordMeshKind(ctx: ?*anyopaque, kind: u64, version: u32, _: ?*anyopaque, capacity: u32) callconv(.c) i32 {
    const requested: *u64 = @ptrCast(@alignCast(ctx.?));
    if (version == 1 and capacity == @sizeOf(nx.MeshFxApi)) requested.* = kind;
    return -2;
}

test "optional mesh ordering queries distinct kinds and handles unsupported hosts" {
    var requested: u64 = 0;
    const twod = nx.TwoDApiV1{ .context = &requested, .get_extension_api = recordMeshKind };
    try std.testing.expect(nx.getMeshFxInstances(twod) == null);
    try std.testing.expectEqual(@as(u64, 7), requested);
    try std.testing.expect(nx.getMeshFxSharedDepth(twod) == null);
    try std.testing.expectEqual(@as(u64, 6), requested);
    try std.testing.expect(nx.getMeshFx(twod) == null);
    try std.testing.expectEqual(@as(u64, 5), requested);
}

test "ring closes, a folded sector fits exact storage and ribbon respects its budget" {
    const fx = nx.mesh_fx;
    var points: [48]nx.MeshFxVertex = undefined;
    const ring = try (fx.Arc{ .inner = 1, .outer = 2 }).write(&points, 8);
    try std.testing.expect(ring[0].x == ring[47].x and ring[0].y == ring[47].y and ring[47].u == 1);
    const fan = try (fx.Arc{ .inner = 0, .outer = 2, .sweep = 1.5, .fold_height = 0.25 }).write(points[0..12], 4);
    try std.testing.expect(fan.len == 12 and fan[2].z == 0.25 and fan[5].z == 0);
    const edges = [_]fx.Edge{
        .{ .left = .{ 0, 0, 0 }, .right = .{ 1, 0, 0 } },
        .{ .left = .{ 0, 2, 1 }, .right = .{ 1, 2, 1 }, .rgba = 0x00ffffff },
    };
    try std.testing.expectError(error.Capacity, fx.ribbon(points[0..5], &edges));
    const trail = try fx.ribbon(&points, &edges);
    try std.testing.expect(trail.len == 6 and trail[5].z == 1 and trail[5].rgba == 0x00ffffff);
}

const MeshCapture = struct {
    ring: [192]nx.MeshFxVertex = undefined,
    center: [3]f32 = undefined,
    rotation: [4]f32 = undefined,
    count: u32 = 0,
    detail: u32 = 0,

    fn capture(ctx: ?*anyopaque, ptr: ?[*]const nx.MeshFxInstance, n: u32) callconv(.c) i32 {
        const self: *MeshCapture = @ptrCast(@alignCast(ctx.?));
        const draws = ptr orelse return -1;
        if (n < 3 or draws[0].draw.vertex_count != self.ring.len or draws[1].draw.vertices != draws[2].draw.vertices) return -1;
        @memcpy(&self.ring, draws[0].draw.vertices[0..self.ring.len]);
        self.count = n;
        self.detail = draws[1].draw.vertex_count;
        self.center = draws[0].translation;
        self.rotation = draws[1].rotation;
        return 0;
    }
};

test "paused split blades reuse one mesh and reduced detail keeps the hit boundary" {
    const fx = nx.mesh_fx;
    var capture = MeshCapture{};
    const api = nx.MeshFxInstanceApi{ .context = &capture, .submit = MeshCapture.capture };
    const region = fx.Region{ .high = 1, .low = 2, .id = 1 };
    const blades = [_]fx.Snapshot.Blade{
        .{ .center = .{ 3, 4, 0 }, .turn = 0.7, .flip = 1 },
        .{ .center = .{ -3, 4, 0 }, .turn = -0.7, .flip = 2 },
    };
    var sample = fx.Snapshot{ .impact = .{ 2, 3, 0 }, .radius = 4, .blades = &blades };
    try std.testing.expect(try sample.submit(api, region, region));
    const before = capture;
    try std.testing.expect(try sample.submit(api, region, region));
    try std.testing.expectEqualDeep(before, capture);
    sample.reduced = true;
    try std.testing.expect(try sample.submit(api, region, region));
    try std.testing.expect(capture.detail < before.detail and capture.count == before.count);
    try std.testing.expectEqualDeep(before.ring, capture.ring);
    try std.testing.expectEqualDeep(sample.impact, capture.center);
}

test "simulation phase drives orbit, separation and return without a wall clock" {
    var fixture = nx.mesh_fx.Calibration{};
    const origin = nx.mesh_fx.Point{ 1, 2, 0 };
    const quarter = try fixture.sample(origin, 3, 0.25);
    try std.testing.expectApproxEqAbs(@as(f32, 5), quarter.blades[0].center[1], 0.00001);
    try std.testing.expectApproxEqAbs(@as(f32, -1), quarter.blades[1].center[1], 0.00001);
    const returned = try fixture.sample(origin, 3, 1);
    try std.testing.expectEqualDeep(origin, returned.blades[0].center);
    try std.testing.expectEqualDeep(origin, returned.blades[1].center);
    try std.testing.expectError(error.InvalidGeometry, fixture.sample(origin, 3, -1));
}
