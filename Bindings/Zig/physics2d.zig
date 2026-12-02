const std = @import("std");
pub const extension_kind: u64 = 4;
pub const Vec2 = extern struct { x: f32 = 0, y: f32 = 0 };
pub const Handle = extern struct { owner: u64 = 0, index: u32 = 0, generation: u32 = 0 };
pub const PoolHandle = extern struct { owner: u64 = 0, index: u32 = 0, generation: u32 = 0 };
pub fn poolHandle(value: anytype) PoolHandle {
    return .{ .owner = value.owner, .index = value.index, .generation = value.generation };
}
pub const Fixture = extern struct {
    kind: u32 = 1,
    flags: u32 = 0,
    center: Vec2 = .{},
    half_extent: Vec2 = .{ .x = 0.5, .y = 0.5 },
    radius: f32 = 0.5,
    angle: f32 = 0,
    density: f32 = 1,
    friction: f32 = 0.6,
    restitution: f32 = 0,
    rolling_resistance: f32 = 0,
    tangent_speed: f32 = 0,
    category: u64 = 1,
    mask: u64 = std.math.maxInt(u64),
    group: i32 = 0,
    vertex_count: u32 = 0,
    vertices: [64]Vec2 = [_]Vec2{.{}} ** 64,
};
pub const Body = extern struct {
    type: u32 = 2,
    flags: u32 = 28,
    velocity: Vec2 = .{},
    angular_velocity: f32 = 0,
    linear_damping: f32 = 0,
    angular_damping: f32 = 0,
    gravity_scale: f32 = 1,
    sleep_threshold: f32 = 0.05,
    fixture_count: u32 = 0,
    fixtures: ?[*]const Fixture = null,
};
pub const BodyState = extern struct {
    position: Vec2 = .{},
    velocity: Vec2 = .{},
    local_center: Vec2 = .{},
    angle: f32 = 0,
    angular_velocity: f32 = 0,
    mass: f32 = 0,
    inertia: f32 = 0,
    flags: u32 = 0,
    reserved: u32 = 0,
};
pub const Joint = extern struct {
    kind: u32 = 0,
    flags: u32 = 0,
    a: Handle = .{},
    b: Handle = .{},
    anchor_a: Vec2 = .{},
    anchor_b: Vec2 = .{},
    axis: Vec2 = .{ .x = 1 },
    target: Vec2 = .{},
    reference_angle: f32 = 0,
    length: f32 = 1,
    minimum: f32 = 0,
    maximum: f32 = 1,
    hertz: f32 = 5,
    damping_ratio: f32 = 0.7,
    motor_speed: f32 = 0,
    max_motor_force: f32 = 100,
    max_motor_torque: f32 = 100,
    max_force: f32 = 1000,
    max_torque: f32 = 1000,
    correction_factor: f32 = 0.3,
};
pub const JointState = extern struct {
    force: Vec2 = .{},
    torque: f32 = 0,
    reserved: u32 = 0,
};
pub const World = extern struct {
    gravity: Vec2 = .{ .y = -9.81 },
    step: f64 = 1.0 / 60.0,
    substeps: u32 = 4,
    max_steps: u32 = 8,
};
pub const Query = extern struct {
    geometry: Fixture = .{},
    from: Vec2 = .{},
    to: Vec2 = .{},
    angle: f32 = 0,
    flags: u32 = 1,
    category: u64 = 1,
    mask: u64 = std.math.maxInt(u64),
    group: i32 = 0,
    reserved: u32 = 0,
    exclude: Handle = .{},
};
pub const Hit = extern struct {
    body: Handle = .{},
    fixture: u32 = 0,
    reserved: u32 = 0,
    point: Vec2 = .{},
    normal: Vec2 = .{},
    fraction: f32 = 0,
    reserved2: u32 = 0,
};
pub const Event = extern struct {
    kind: u32 = 0,
    fixture_a: u32 = 0,
    fixture_b: u32 = 0,
    reserved: u32 = 0,
    a: Handle = .{},
    b: Handle = .{},
    point: Vec2 = .{},
    normal: Vec2 = .{},
    speed: f32 = 0,
    reserved2: u32 = 0,
};
pub const Owner = extern struct {
    kind: u32 = 0,
    reserved: u32 = 0,
    entity: u64 = 0,
    instance_owner: u64 = 0,
    instance_index: u32 = 0,
    instance_generation: u32 = 0,
};
pub const Api = extern struct {
    struct_size: u32 = @sizeOf(Api),
    abi_version: u32 = 1,
    context: ?*anyopaque = null,
    set_entity_body: ?*const fn (?*anyopaque, u64, ?*const Body, ?*Handle) callconv(.c) i32 = null,
    get_entity_body: ?*const fn (?*anyopaque, u64, ?*Handle) callconv(.c) i32 = null,
    set_instance_body: ?*const fn (?*anyopaque, ?*const PoolHandle, ?*const Body, ?*Handle) callconv(.c) i32 = null,
    get_instance_body: ?*const fn (?*anyopaque, ?*const PoolHandle, ?*Handle) callconv(.c) i32 = null,
    read_body: ?*const fn (?*anyopaque, Handle, ?*BodyState) callconv(.c) i32 = null,
    write_body: ?*const fn (?*anyopaque, Handle, ?*const BodyState) callconv(.c) i32 = null,
    set_mass: ?*const fn (?*anyopaque, Handle, f32, f32, Vec2) callconv(.c) i32 = null,
    apply_force: ?*const fn (?*anyopaque, Handle, Vec2, Vec2, u32) callconv(.c) i32 = null,
    apply_torque: ?*const fn (?*anyopaque, Handle, f32, u32) callconv(.c) i32 = null,
    create_joint: ?*const fn (?*anyopaque, ?*const Joint, ?*Handle) callconv(.c) i32 = null,
    destroy_joint: ?*const fn (?*anyopaque, Handle) callconv(.c) i32 = null,
    read_joint: ?*const fn (?*anyopaque, Handle, ?*JointState) callconv(.c) i32 = null,
    get_settings: ?*const fn (?*anyopaque, ?*World) callconv(.c) i32 = null,
    set_settings: ?*const fn (?*anyopaque, ?*const World) callconv(.c) i32 = null,
    raycast: ?*const fn (?*anyopaque, ?*const Query, ?[*]Hit, u32, ?*u32) callconv(.c) i32 = null,
    overlap: ?*const fn (?*anyopaque, ?*const Query, ?[*]Hit, u32, ?*u32) callconv(.c) i32 = null,
    sweep: ?*const fn (?*anyopaque, ?*const Query, ?[*]Hit, u32, ?*u32) callconv(.c) i32 = null,
    read_events: ?*const fn (?*anyopaque, ?[*]Event, u32, ?*u32) callconv(.c) i32 = null,
    describe_body: ?*const fn (?*anyopaque, Handle, ?*Owner) callconv(.c) i32 = null,
    pub fn valid(self: *const Api) bool {
        return self.struct_size >= @sizeOf(Api) and self.abi_version == 1 and
            self.set_entity_body != null and
            self.get_entity_body != null and
            self.set_instance_body != null and
            self.get_instance_body != null and
            self.read_body != null and
            self.write_body != null and
            self.set_mass != null and
            self.apply_force != null and
            self.apply_torque != null and
            self.create_joint != null and
            self.destroy_joint != null and
            self.read_joint != null and
            self.get_settings != null and
            self.set_settings != null and
            self.raycast != null and
            self.overlap != null and
            self.sweep != null and
            self.read_events != null and
            self.describe_body != null;
    }
};
