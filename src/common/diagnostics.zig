// Opt-in, text-only diagnostics. No files are created without -log PATH.
const std = @import("std");
const v = @import("../vision/vision.zig");
const w = @import("../core/win32.zig");
const prof = @import("profile.zig");
const alloc = std.heap.page_allocator;
var file: ?std.fs.File = null;
var buffer: [64 * 1024]u8 = undefined;
var used: usize = 0;
var started: i64 = 0;

pub fn enabled() bool { return file != null; }

fn warning(comptime message: []const u8) void {
    _ = w.MessageBoxW(null, w.wstr(message), w.wstr("Complexweeper 日志"), 0x30);
}

pub fn init() void {
    const args = std.process.argsAlloc(alloc) catch return;
    defer std.process.argsFree(alloc, args);
    var i: usize = 1;
    while (i < args.len) : (i += 1) {
        if (!std.mem.eql(u8, args[i], "-log")) continue;
        if (i + 1 >= args.len or args[i + 1].len == 0 or std.mem.eql(u8, args[i + 1], "-log")) {
            warning("用法：Complexweeper_Auto.exe -log 输出文件名.txt");
            return;
        }
        const path = args[i + 1];
        file = if (std.fs.path.isAbsolute(path))
            std.fs.createFileAbsolute(path, .{}) catch null
        else
            std.fs.cwd().createFile(path, .{}) catch null;
        if (file == null) {
            warning("无法创建指定的日志文件，程序将继续运行但不记录日志。请检查路径和写入权限。");
            return;
        }
        started = prof.now();
        log("log_enabled path={s} QPC trace=5 text_only=true", .{path});
        return;
    }
}

pub fn flush() void {
    const f = file orelse return;
    if (used == 0) return;
    const scope = prof.enter(.log_io);
    defer scope.leave();
    f.writeAll(buffer[0..used]) catch {
        used = 0;
        f.close();
        file = null;
        return;
    };
    used = 0;
}

pub fn finish() void {
    flush();
    if (file) |f| f.close();
    file = null;
}

pub fn log(comptime fmt: []const u8, args: anytype) void {
    if (!enabled()) return;
    const scope = prof.enter(.log_format);
    defer scope.leave();
    var buf: [8192]u8 = undefined;
    const prefix = std.fmt.bufPrint(&buf, "[{d:.3} ms] ", .{prof.ms(prof.now() - started)}) catch return;
    const line = std.fmt.bufPrint(buf[prefix.len..], fmt, args) catch return;
    const end = prefix.len + line.len;
    if (end + 2 > buf.len) return;
    buf[end] = '\r';
    buf[end + 1] = '\n';
    if (used + end + 2 > buffer.len) flush();
    if (!enabled()) return;
    @memcpy(buffer[used..][0 .. end + 2], buf[0 .. end + 2]);
    used += end + 2;
}

// Keep the original screenshot-dump behavior disabled, even with -log.
pub fn saveBmp(img: v.Image, name: []const u8) bool {
    _ = img;
    _ = name;
    return false;
}
