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
    try std.testing.expect(nx.getMeshFxSharedDepth(twod) == null);
    try std.testing.expectEqual(@as(u64, 6), requested);
    try std.testing.expect(nx.getMeshFx(twod) == null);
    try std.testing.expectEqual(@as(u64, 5), requested);
}
