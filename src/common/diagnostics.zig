// Diagnostics are disabled in this build. The program never creates an
// external log, screenshot or dump file; all runtime feedback stays on screen.
const v = @import("../vision/vision.zig");

pub fn init() void {}
pub fn finish() void {}
pub fn flush() void {}

pub fn log(comptime fmt: []const u8, args: anytype) void {
    _ = fmt;
    _ = args;
}

pub fn saveBmp(img: v.Image, name: []const u8) bool {
    _ = img;
    _ = name;
    return false;
}
