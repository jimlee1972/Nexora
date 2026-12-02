pub const extension_kind: u64 = 2;
pub const Target = extern struct {
    kind: u32 = 0,
    reserved: u32 = 0,
    identity: u64 = 0,
    index: u32 = 0,
    generation: u32 = 0,
};
pub fn entity(id: u64) Target {
    return .{ .identity = id };
}
pub fn instance(handle: anytype) Target {
    return .{ .kind = 1, .identity = handle.owner, .index = handle.index, .generation = handle.generation };
}
pub const Value = extern struct { type: u32 = 0, reserved: u32 = 0, integer: i64 = 0, floating: f64 = 0 };
pub const Playback = extern struct { speed: f64 = 1, flags: u32 = 2, reserved: u32 = 0 };
pub const State = extern struct { state: u32 = 0, region: u32 = 0, source_high: u64 = 0, source_low: u64 = 0, finished: u32 = 0, reserved: u32 = 0 };
pub const Api = extern struct {
    struct_size: u32 = @sizeOf(Api),
    abi_version: u32 = 1,
    context: ?*anyopaque = null,
    bind: ?*const fn (?*anyopaque, *const Target, ?*const anyopaque, u32) callconv(.c) i32 = null,
    set_parameter: ?*const fn (?*anyopaque, *const Target, u32, *const Value) callconv(.c) i32 = null,
    get_parameter: ?*const fn (?*anyopaque, *const Target, u32, *Value) callconv(.c) i32 = null,
    set_playback: ?*const fn (?*anyopaque, *const Target, *const Playback) callconv(.c) i32 = null,
    get_playback: ?*const fn (?*anyopaque, *const Target, *Playback) callconv(.c) i32 = null,
    advance: ?*const fn (?*anyopaque, *const Target, f64, *State) callconv(.c) i32 = null,
    read_state: ?*const fn (?*anyopaque, *const Target, *State) callconv(.c) i32 = null,
    save: ?*const fn (?*anyopaque, *const Target, ?*anyopaque, u32, *u32) callconv(.c) i32 = null,
    restore: ?*const fn (?*anyopaque, *const Target, *const anyopaque, u32) callconv(.c) i32 = null,
    read_events: ?*const fn (?*anyopaque, *const Target, ?*anyopaque, u32, *u32) callconv(.c) i32 = null,
    pub fn valid(self: Api) bool {
        if (self.struct_size < @sizeOf(Api) or self.abi_version != 1) return false;
        inline for (.{ "bind", "set_parameter", "get_parameter", "set_playback", "get_playback", "advance", "read_state", "save", "restore", "read_events" }) |field| {
            if (@field(self, field) == null) return false;
        }
        return true;
    }
};
