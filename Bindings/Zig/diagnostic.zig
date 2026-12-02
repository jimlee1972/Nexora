//! Blocking holds for DEV ONLY capture/IO fixtures; never a gameplay timing source.
//! Direct OS calls avoid Zig IO cancellation TLS that would pin macOS game modules.
const std = @import("std");
const builtin = @import("builtin");

pub fn sleep(nanoseconds: u64) void {
    if (nanoseconds == 0) return;
    if (builtin.os.tag == .windows) {
        var interval: std.os.windows.LARGE_INTEGER = -@as(i64, @intCast(@max(1, nanoseconds / 100)));
        _ = std.os.windows.ntdll.NtDelayExecution(.FALSE, &interval);
    } else {
        var remaining = std.posix.timespec{
            .sec = @intCast(nanoseconds / std.time.ns_per_s),
            .nsec = @intCast(nanoseconds % std.time.ns_per_s),
        };
        while (true) {
            switch (std.posix.errno(std.posix.system.nanosleep(&remaining, &remaining))) {
                .INTR => continue,
                else => return,
            }
        }
    }
}

/// macOS library panic: preserve the message and fatal trap without Zig IO/TLS owners.
pub fn panic(message: []const u8, return_address: ?usize) noreturn {
    @branchHint(.cold);
    _ = return_address;
    _ = std.c.write(2, message.ptr, message.len);
    @trap();
}
