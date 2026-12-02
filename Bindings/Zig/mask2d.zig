pub const extension_kind: u64 = 3;
pub const PoolHandle = extern struct { owner: u64 = 0, index: u32 = 0, generation: u32 = 0 };
pub fn poolHandle(value: anytype) PoolHandle {
    return .{ .owner = value.owner, .index = value.index, .generation = value.generation };
}
pub const Mask = extern struct {
    source_high: u64 = 0,
    source_low: u64 = 0,
    cutoff: f32 = 0.5,
    opacity: f32 = 1,
    flags: u32 = 4,
    reserved: u32 = 0,
};
pub const Receiver = extern struct { root: u64 = 0, interaction: u32 = 0, reserved: u32 = 0 };
pub const Api = extern struct {
    struct_size: u32 = @sizeOf(Api),
    abi_version: u32 = 1,
    context: ?*anyopaque = null,
    set_mask: ?*const fn (?*anyopaque, u64, ?*const Mask) callconv(.c) i32 = null,
    get_mask: ?*const fn (?*anyopaque, u64, *Mask) callconv(.c) i32 = null,
    set_receiver: ?*const fn (?*anyopaque, u64, ?*const Receiver) callconv(.c) i32 = null,
    get_receiver: ?*const fn (?*anyopaque, u64, *Receiver) callconv(.c) i32 = null,
    read_instances: ?*const fn (?*anyopaque, [*]const PoolHandle, u32, [*]Receiver) callconv(.c) i32 = null,
    write_instances: ?*const fn (?*anyopaque, [*]const PoolHandle, [*]const Receiver, u32) callconv(.c) i32 = null,
    pub fn valid(self: Api) bool {
        if (self.struct_size < @sizeOf(Api) or self.abi_version != 1) return false;
        inline for (.{ "set_mask", "get_mask", "set_receiver", "get_receiver", "read_instances", "write_instances" }) |field|
            if (@field(self, field) == null) return false;
        return true;
    }
};
