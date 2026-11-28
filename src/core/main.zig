// 纯截图驱动的自动游玩：不读取游戏进程/窗口句柄，也不访问隐藏状态。
//
// 本文件是引擎，结构如下：
//   · Win32 extern 与常量        —— 窗口样式、置顶标志、输入结构布局
//   · Surface                    —— DIB 位图、GDI 文字、分层窗口呈现、标签缓存
//   · 性能/统计/日志              —— QPC 计时、每局/每动作报告
//   · 全局状态                    —— 棋盘、棋盘几何、窗口句柄、行动计划
//   · 截图与输入                  —— snap/BitBlt 抓屏、click/clickCell 模拟点击
//   · 决策                        —— choose/planFlags/checkFace/step
//   · 渲染                        —— draw/drawBadge/tileLabel
//   · proc                       —— 窗口过程（触摸、Esc、穿透、不激活）
// 窗口的生命周期和主循环在 src/main.zig，那里是按阶段排列的入口流程。
const std = @import("std");
const w = @import("win32.zig");
const v = @import("../vision/vision.zig");
const m = @import("../solver/model.zig");
const s = @import("../solver/solver.zig");
const R = v.Rect;
const diag = @import("../common/diagnostics.zig");
const prof = @import("../common/profile.zig");
const timing = @import("../solver/face_policy.zig");
extern fn cw_count_stats([*]u64) void;
extern fn cw_profile_stage_start(c_int) void;
extern fn cw_profile_stage_read([*]f64, [*]u32) void;
const solver_phase_names = [_][]const u8{
    "propagate", "pair_proof", "local_infer", "typed_exact", "typed_approx", "cluster_bp",
    "risk_refine", "extended_proof", "region_enhance", "global_proof", "type_refine",
};
pub extern fn cw_prepare_uiaccess() c_int;
pub extern "user32" fn PeekMessageW(*w.MSG, w.HWND, u32, u32, u32) callconv(.c) w.BOOL;
pub extern "user32" fn MsgWaitForMultipleObjectsEx(u32, ?[*]const w.HANDLE, u32, u32, u32) callconv(.c) u32;
pub extern "kernel32" fn SwitchToThread() callconv(.c) w.BOOL;
const FileTime = extern struct { low: u32, high: u32 };
extern "kernel32" fn GetCurrentProcess() callconv(.c) w.HANDLE;
extern "kernel32" fn GetProcessTimes(w.HANDLE, *FileTime, *FileTime, *FileTime, *FileTime) callconv(.c) w.BOOL;
pub extern "kernel32" fn GetLastError() callconv(.c) u32;
pub extern "kernel32" fn SetThreadExecutionState(u32) callconv(.c) u32;
extern "user32" fn IsWindowVisible(w.HWND) callconv(.c) w.BOOL;
const top: w.HWND = @ptrFromInt(@as(usize, @bitCast(@as(isize, -1))));
pub const EX_LAYERED = 0x80000;
pub const EX_TRANSPARENT = 0x20;
pub const EX_NOACTIVATE = 0x08000000;
pub const EX_TOOLWINDOW = 0x80;
pub const EX_TOPMOST = 8;
pub const ES_SYSTEM_REQUIRED: u32 = 0x00000001;
pub const ES_DISPLAY_REQUIRED: u32 = 0x00000002;
pub const ES_CONTINUOUS: u32 = 0x80000000;
pub const KEEP_TOP_INTERVAL_MS: u64 = 250;
const SWP_KEEP_TOP: u32 = 0x0001 | 0x0002 | 0x0010 | 0x0200; // 标志位：不改尺寸、不移动、不激活、不改宿主 Z 序
const Blend = extern struct { op: u8 = 0, flags: u8 = 0, alpha: u8 = 255, format: u8 = 1 };
const Size = extern struct { cx: i32, cy: i32 };
extern "user32" fn UpdateLayeredWindow(w.HWND, w.HDC, *const w.POINT, *const Size, w.HDC, *const w.POINT, u32, *const Blend, u32) callconv(.c) w.BOOL;
pub extern "user32" fn RegisterTouchWindow(w.HWND, u32) callconv(.c) w.BOOL;
extern "user32" fn CloseTouchInputHandle(w.HANDLE) callconv(.c) w.BOOL;
pub extern "user32" fn GetAsyncKeyState(i32) callconv(.c) i16;
extern "user32" fn SetCursorPos(i32, i32) callconv(.c) w.BOOL;
const MouseInput = extern struct { dx: i32 = 0, dy: i32 = 0, data: u32 = 0, flags: u32 = 0, time: u32 = 0, extra: usize = 0 };
// x64 Win32 ABI 下 INPUT 联合体里最大的是 MOUSEINPUT，按它的布局声明。
const MouseEvent = extern struct { kind: u32 = 0, mouse: MouseInput = .{} };
extern "user32" fn SendInput(u32, [*]const MouseEvent, i32) callconv(.c) u32;
comptime {
    if (@sizeOf(usize) == 8 and @sizeOf(MouseEvent) != 40) @compileError("unexpected Win32 INPUT layout");
}
extern "user32" fn GetMessageExtraInfo() callconv(.c) isize;
pub extern "kernel32" fn QueryPerformanceFrequency(*i64) callconv(.c) w.BOOL;
extern "dwmapi" fn DwmFlush() callconv(.c) i32;
extern "gdi32" fn GdiFlush() callconv(.c) w.BOOL;
const Surface = struct {
    dc: w.HDC = null,
    bmp: w.HBITMAP = null,
    old: w.HGDIOBJ = null,
    pixels: []u32 = &.{},
    width: i32 = 0,
    height: i32 = 0,
    pub fn deinit(self: *Surface) void {
        if (self.dc != null) {
            if (self.old != null) _ = w.SelectObject(self.dc, self.old);
            if (self.bmp != null) _ = w.DeleteObject(self.bmp);
            _ = w.DeleteDC(self.dc);
        }
        self.* = .{};
    }
    fn ensure(self: *Surface, ww: i32, hh: i32) bool {
        if (ww <= 0 or hh <= 0) return false;
        if (self.dc != null and self.width == ww and self.height == hh) return true;
        const ps = prof.enter(.dib_alloc);
        defer ps.leave();
        self.deinit();
        self.dc = w.CreateCompatibleDC(null);
        if (self.dc == null) return false;
        var p: ?*anyopaque = null;
        const info = w.BITMAPINFO{ .bmiHeader = .{ .biSize = @sizeOf(w.BITMAPINFOHEADER), .biWidth = ww, .biHeight = -hh, .biPlanes = 1, .biBitCount = 32, .biCompression = 0, .biSizeImage = 0, .biXPelsPerMeter = 0, .biYPelsPerMeter = 0, .biClrUsed = 0, .biClrImportant = 0 }, .bmiColors = .{.{ .rgbBlue = 0, .rgbGreen = 0, .rgbRed = 0, .rgbReserved = 0 }} };
        self.bmp = w.CreateDIBSection(self.dc, &info, 0, &p, null, 0);
        if (self.bmp == null or p == null) {
            self.deinit();
            return false;
        }
        self.old = w.SelectObject(self.dc, self.bmp);
        self.width = ww;
        self.height = hh;
        const ptr: [*]u32 = @ptrCast(@alignCast(p.?));
        self.pixels = ptr[0 .. @as(usize, @intCast(ww)) * @as(usize, @intCast(hh))];
        return true;
    }
    fn rect(self: *Surface, r: R, col: u32) void {
        const x0 = @max(0, r.x);
        const y0 = @max(0, r.y);
        const x1 = @min(self.width, r.x + r.w);
        const y1 = @min(self.height, r.y + r.h);
        if (x0 >= x1 or y0 >= y1) return;
        var yy = y0;
        while (yy < y1) : (yy += 1) {
            const off = @as(usize, @intCast(yy * self.width));
            @memset(self.pixels[off + @as(usize, @intCast(x0)) .. off + @as(usize, @intCast(x1))], col);
        }
    }
    fn text(self: *Surface, r: R, t: []const u16, size: i32, center: bool) void {
        const ps = prof.enter(.render_text);
        defer ps.leave();
        const font = w.CreateFontW(-size, 0, 0, 0, 600, 0, 0, 0, 1, 0, 0, 3, 0, w.wstr("Microsoft YaHei"));
        const old = w.SelectObject(self.dc, font);
        _ = w.SetBkMode(self.dc, 1);
        _ = w.SetTextColor(self.dc, 0xffffff);
        var rc = w.RECT{ .left = r.x, .top = r.y, .right = r.x + r.w, .bottom = r.y + r.h };
        _ = w.DrawTextW(self.dc, @ptrCast(t.ptr), @intCast(t.len), &rc, 0x20 | 0x4 | @as(u32, if (center) 1 else 0));
        _ = GdiFlush();
        // GDI 画的文字没有抗锯齿；把白色笔画的 alpha 恢复成不透明。
        var yy = @max(0, r.y);
        while (yy < @min(self.height, r.y + r.h)) : (yy += 1) {
            var xx = @max(0, r.x);
            while (xx < @min(self.width, r.x + r.w)) : (xx += 1) {
                const p = &self.pixels[@intCast(yy * self.width + xx)];
                if (p.* & 0xffffff == 0xffffff) p.* = 0xffffffff;
            }
        }
        _ = w.SelectObject(self.dc, old);
        _ = w.DeleteObject(font);
    }
    fn ascii(self: *Surface, r: R, t: []const u8, size: i32, center: bool) void {
        var buf: [256]u16 = undefined;
        self.text(r, w.asciiToW(&buf, t), size, center);
    }
    fn present(self: *Surface, hw: w.HWND, x: i32, y: i32) void {
        const ps = prof.enter(.render_present);
        defer ps.leave();
        const pt = w.POINT{ .x = x, .y = y };
        const sz = Size{ .cx = self.width, .cy = self.height };
        const src = w.POINT{ .x = 0, .y = 0 };
        const blend = Blend{};
        if (UpdateLayeredWindow(hw, null, &pt, &sz, self.dc, &src, 0, &blend, 2) == 0) {
            diag.log("UpdateLayeredWindow error={d}", .{GetLastError()});
            return;
        }
        // 主循环会定时重申 Z 序，防止任务管理器的“总在最前”盖上来；
        // 这里只负责恢复可见性。
        if (IsWindowVisible(hw) == 0) {
            _ = w.ShowWindow(hw, 4);
            _ = w.SetWindowPos(hw, top, 0, 0, 0, 0, SWP_KEEP_TOP);
        }
    }
};
pub var capture: Surface = .{};
pub var small_capture: Surface = .{};
pub var face_capture: Surface = .{};
pub var desktop_dc: w.HDC = null;
pub var layer: Surface = .{};
pub var badge_layer: Surface = .{};
// 大量重复的小概率标签只画一次缓存起来，避免每帧创建几百次 GDI 字体。
const Label = struct { key: [32]u8 = [_]u8{0} ** 32, len: usize = 0, size: i32 = 0, valid: bool = false, pixels: [80 * 28]u32 = undefined };
// 放在 BSS 段：像素缓冲区很大，由加载器清零初始化。
var labels: [256]Label = undefined;
pub var label_surface: Surface = .{};
fn tileLabel(r: R, t: []const u8, size: i32) void {
    if (t.len > 32 or size > 22) {
        layer.ascii(r, t, size, true);
        return;
    }
    var hash: usize = @intCast(size);
    for (t) |c| hash = hash *% 31 +% c;
    const e = &labels[hash % labels.len];
    if (!e.valid or e.size != size or e.len != t.len or !std.mem.eql(u8, e.key[0..e.len], t)) {
        if (!label_surface.ensure(80, 28)) return;
        @memset(label_surface.pixels, 0);
        label_surface.ascii(.{ .x = 0, .y = 0, .w = 80, .h = 28 }, t, size, true);
        @memcpy(&e.pixels, label_surface.pixels);
        e.len = t.len;
        e.size = size;
        e.valid = true;
        @memcpy(e.key[0..t.len], t);
    }
    const ox = r.x + @divTrunc(r.w - 80, 2);
    const oy = r.y + @divTrunc(r.h - 28, 2);
    var y = @max(@max(0, r.y), oy);
    while (y < @min(@min(layer.height, r.y + r.h), oy + 28)) : (y += 1) {
        var x = @max(@max(0, r.x), ox);
        while (x < @min(@min(layer.width, r.x + r.w), ox + 80)) : (x += 1) {
            if (e.pixels[@intCast((y - oy) * 80 + x - ox)] == 0xffffffff) layer.pixels[@intCast(y * layer.width + x)] = 0xffffffff;
        }
    }
}
const Perf = struct { captures: u64 = 0, capture_ticks: i64 = 0, pixels: u64 = 0, audits: u64 = 0, audit_ticks: i64 = 0, counters: u64 = 0, counter_ticks: i64 = 0, solves: u64 = 0, solve_ticks: i64 = 0, renders: u64 = 0, render_ticks: i64 = 0, reused: u64 = 0, local_ticks: i64 = 0, reacquires: u64 = 0, frame_polls: u64 = 0, confirmed: u64 = 0, confirm_ticks: i64 = 0, face_reads: u64 = 0, face_ticks: i64 = 0, prechecks: u64 = 0, precheck_ticks: i64 = 0, input_ticks: i64 = 0, interval_ticks: i64 = 0, loop_ticks: i64 = 0 };
pub var perf: Perf = .{};
pub var perf_at: u64 = 0;
var perf_clicks: usize = 0;
pub fn qpc() i64 {
    var t: i64 = 0;
    _ = w.QueryPerformanceCounter(&t);
    return t;
}
fn millis(t: i64) f64 {
    return @as(f64, @floatFromInt(t)) * 1000 / @as(f64, @floatFromInt(@max(qpc_frequency, 1)));
}
pub fn reportPerf() void {
    const now = w.GetTickCount64();
    if (now - perf_at < 3000) return;
    diag.log("perf interval={d}ms clicks={d} captures={d} pixels={d} capture={d:.1}ms local={d:.1}ms audits={d}/{d:.1}ms counters={d}/{d:.1}ms solves={d}/{d:.1}ms reuse_safe={d} draws={d}/{d:.1}ms reacquires={d} unchanged_polls={d} confirmed={d} confirm_wait={d:.1}ms", .{ now - perf_at, clicks - perf_clicks, perf.captures, perf.pixels, millis(perf.capture_ticks), millis(perf.local_ticks), perf.audits, millis(perf.audit_ticks), perf.counters, millis(perf.counter_ticks), perf.solves, millis(perf.solve_ticks), perf.reused, perf.renders, millis(perf.render_ticks), perf.reacquires, perf.frame_polls, perf.confirmed, millis(perf.confirm_ticks) });
    diag.log("runtime face={d}/{d:.1}ms precheck={d}/{d:.1}ms input={d:.1}ms same_coord_wait={d:.1}ms active_step={d:.1}ms", .{ perf.face_reads, millis(perf.face_ticks), perf.prechecks, millis(perf.precheck_ticks), millis(perf.input_ticks), millis(perf.interval_ticks), millis(perf.loop_ticks) });
    const end = prof.snap();
    reportProfile("interval", interval_start, end);
    interval_start = end;
    diag.flush();
    perf = .{};
    perf_at = now;
    perf_clicks = clicks;
}
// 这一组是互斥的墙钟时间统计，和上面可重叠的旧计数器分开。
pub var session_start: prof.Snapshot = .{};
pub var interval_start: prof.Snapshot = .{};
var game_start: prof.Snapshot = .{};
var first_reveal_qpc: i64 = 0;
var first_locate_qpc: i64 = 0;
var game_left_start: usize = 0;
var game_right_start: usize = 0;
var left_clicks: usize = 0;
var right_clicks: usize = 0;
var total_captures: u64 = 0;
var total_pixels: u64 = 0;
var game_capture_start: u64 = 0;
var game_pixel_start: u64 = 0;
var restart_input = false;
pub var game_reported = false;
var action_serial: u64 = 0;
var first_game_cpu: CpuTime = .{};
var last_action_end: i64 = 0;
pub var no_board_overlay = false;
const CpuTime = struct { ok: bool = false, kernel: u64 = 0, user: u64 = 0 };
fn fileTicks(t: FileTime) u64 {
    return (@as(u64, t.high) << 32) | t.low;
}
fn cpuTime() CpuTime {
    var created: FileTime = undefined;
    var exited: FileTime = undefined;
    var kernel: FileTime = undefined;
    var user: FileTime = undefined;
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) == 0) return .{};
    return .{ .ok = true, .kernel = fileTicks(kernel), .user = fileTicks(user) };
}
const CaptureKind = enum(u8) { locate, precheck, poll, face, wave, audit, end };
const CaptureStat = struct { calls: u64 = 0, pixels: u64 = 0, ticks: i64 = 0, max_ticks: i64 = 0 };
var game_captures: [@intFromEnum(CaptureKind.end)]CaptureStat = [_]CaptureStat{.{}} ** @intFromEnum(CaptureKind.end);

const ActionTrace = struct {
    active: bool = false,
    id: u64 = 0,
    i: usize = 0,
    row: usize = 0,
    col: usize = 0,
    right: bool = false,
    flag: ?u8 = null,
    before: prof.Snapshot = .{},
    sent_at: i64 = 0,
    first_change: i64 = 0,
    gap_ms: f64 = 0,
    requested: usize = 0,
    sent: usize = 0,
    precheck_ms: f64 = 0,
    polls: u64 = 0,
    unchanged: u64 = 0,
    intermediate: u64 = 0,
    unrecognized: u64 = 0,
    face_busy: u64 = 0,
    next_wait_report: u64 = 100,
    changed: usize = 0,
    captures: u64 = 0,
    pixels: u64 = 0,
};
var action: ActionTrace = .{};
fn captureTime(a: prof.Snapshot, b: prof.Snapshot) f64 {
    return a.time(b, .bitblt) + a.time(b, .gdi_flush) + a.time(b, .desktop_dc);
}
fn recognitionTime(a: prof.Snapshot, b: prof.Snapshot) f64 {
    return a.time(b, .cell_hash) + a.time(b, .cell_match) + a.time(b, .face_match) + a.time(b, .counter_decode) + a.time(b, .header_hash) + a.time(b, .counter_apply) + a.time(b, .wave) + a.time(b, .audit);
}
fn renderTime(a: prof.Snapshot, b: prof.Snapshot) f64 {
    return a.time(b, .render_cpu) + a.time(b, .render_text) + a.time(b, .render_present) + a.time(b, .badge);
}
pub fn reportProfile(tag: []const u8, before: prof.Snapshot, end: prof.Snapshot) void {
    const wall = end.elapsed(before);
    var sum: f64 = 0;
    for (0..prof.count) |i| {
        sum += end.time(before, @enumFromInt(i));
    }
    diag.log("profile {s} wall_ms={d:.3} accounted_ms={d:.3} delta_ms={d:.6}", .{ tag, wall, sum, wall - sum });
    for (0..prof.count) |i| {
        const k: prof.Kind = @enumFromInt(i);
        const t = end.time(before, k);
        const n = end.num(before, k);
        if (t != 0 or n != 0) diag.log("profile {s} phase={s} ms={d:.3} calls={d} share={d:.2}%", .{ tag, @tagName(k), t, n, if (wall > 0) t * 100 / wall else 0 });
    }
}
pub fn startGame() void {
    game_start = prof.snap();
    game_left_start = left_clicks;
    game_right_start = right_clicks;
    game_capture_start = total_captures;
    game_pixel_start = total_pixels;
    first_reveal_qpc = 0;
    first_locate_qpc = 0;
    game_reported = false;
    first_game_cpu = cpuTime();
    last_action_end = 0;
    @memset(&game_captures, .{});
}
pub fn reportGame(result: []const u8) void {
    if (game_reported) return;
    game_reported = true;
    const end = prof.snap();
    const play_ms = if (first_reveal_qpc != 0) millis(end.at - first_reveal_qpc) else 0;
    diag.log("game_summary game={d} result={s} wall_ms={d:.3} first_left_to_end_ms={d:.3} first_left_at_ms={d:.3} left={d} right={d} captures={d} pixels={d}", .{ games, result, end.elapsed(game_start), play_ms, if (first_reveal_qpc != 0) millis(first_reveal_qpc - game_start.at) else 0, left_clicks - game_left_start, right_clicks - game_right_start, total_captures - game_capture_start, total_pixels - game_pixel_start });
    const cpu = cpuTime();
    if (cpu.ok and first_game_cpu.ok) diag.log("game_cpu user_ms={d:.3} kernel_ms={d:.3}", .{ @as(f64, @floatFromInt(cpu.user - first_game_cpu.user)) / 10000.0, @as(f64, @floatFromInt(cpu.kernel - first_game_cpu.kernel)) / 10000.0 });
    for (game_captures, 0..) |c, i| {
        if (c.calls != 0) {
            const k: CaptureKind = @enumFromInt(i);
            diag.log("capture_by_reason kind={s} calls={d} pixels={d} total_ms={d:.3} mean_ms={d:.3} max_ms={d:.3}", .{ @tagName(k), c.calls, c.pixels, millis(c.ticks), millis(c.ticks) / @as(f64, @floatFromInt(c.calls)), millis(c.max_ticks) });
        }
    }
    reportProfile("game", game_start, end);
    diag.flush();
}
fn startAction(g: v.Geo, i: usize, right: bool, flag: ?u8) void {
    if (action.active) finishAction("replaced");
    action_serial += 1;
    const now = prof.snap();
    action = .{ .active = true, .id = action_serial, .i = i, .row = i / g.w + 1, .col = i % g.w + 1, .right = right, .flag = flag, .before = now, .gap_ms = if (last_action_end != 0) millis(now.at - last_action_end) else 0, .captures = total_captures, .pixels = total_pixels };
}
pub fn finishAction(result: []const u8) void {
    if (!action.active) return;
    const end = prof.snap();
    const b = action.before;
    const confirm = if (action.sent_at != 0) millis(end.at - action.sent_at) else 0;
    diag.log("action id={d} game={d} kind={s} cell={d},{d} target_flag={any} result={s} requested={d} sent={d} wall_ms={d:.3} precheck_ms={d:.3} confirm_wall_ms={d:.3} first_change_ms={d:.3} gap_since_prev_ms={d:.3} polls={d} unchanged={d} intermediate={d} unrecognized={d} face_busy={d} changed={d}", .{ action.id, games, if (action.right) "flag" else "reveal", action.row, action.col, action.flag, result, action.requested, action.sent, end.elapsed(b), action.precheck_ms, confirm, if (action.sent_at != 0 and action.first_change != 0) millis(action.first_change - action.sent_at) else -1, action.gap_ms, action.polls, action.unchanged, action.intermediate, action.unrecognized, action.face_busy, action.changed });
    diag.log("action_time id={d} capture_calls={d} capture_pixels={d} capture_ms={d:.3} bitblt_ms={d:.3} flush_ms={d:.3} alloc_ms={d:.3} recognition_ms={d:.3} hashes={d} matches={d} same_coord_ms={d:.3} cursor_ms={d:.3} input_ms={d:.3} overlay_ms={d:.3} yield_ms={d:.3} logs_ms={d:.3}", .{ action.id, total_captures - action.captures, total_pixels - action.pixels, captureTime(end, b), end.time(b, .bitblt), end.time(b, .gdi_flush), end.time(b, .dib_alloc), recognitionTime(end, b), end.num(b, .cell_hash), end.num(b, .cell_match), end.time(b, .same_coord_wait), end.time(b, .cursor), end.time(b, .send_input), renderTime(end, b), end.time(b, .yield_thread), end.time(b, .log_format) + end.time(b, .log_io) });
    action.active = false;
    last_action_end = end.at;
}
// 大工作集放在 BSS，启动时初始化一次。
pub var board: m.Board = undefined;
var solution: s.Result = undefined;
pub var solver: s.Solver = undefined;
pub var geo: ?v.Geo = null;
pub var overlay: w.HWND = null;
pub var badge: w.HWND = null;
pub var quit = false;
pub var won = false;
var have_solution = false;
pub var games: usize = 1;
pub var clicks: usize = 0;
var status: []const u16 = w.wstr("正在寻找棋盘");
pub var screen: R = .{ .x = 0, .y = 0, .w = 0, .h = 0 };
pub var retry_at: u64 = 0;
pub var draw_at: u64 = 0;
pub var qpc_frequency: i64 = 0;
pub var recent_clicks = std.AutoHashMap(u64, i64).init(std.heap.page_allocator);
var last_face_at: u64 = 0;
var header_hash: u64 = 0;
var batch_opened: bool = false;
var pending_safe: bool = false;
var counter_dirty: bool = false;
pub var pending: ?usize = null;
var expected_flag: ?u8 = null;
var pending_at: u64 = 0;
var pending_qpc: i64 = 0;
var full_at: u64 = 0;
var changed: usize = 0;
pub var clean_probe = false;
var probe_had_marks = false;
pub var clean_mode = true;
pub var draw_dirty = true;
pub var badge_drawn = false;
var badge_searching = true;
var failed_locations: usize = 0;
var plan: s.Plan = .{};
var flag_cursor: usize = 0;
var click_cursor: usize = 0;
var flag_deadline: u64 = 0;
var round_started: u64 = 0;
var solve_ms: u64 = 0;
var scan_ms: u64 = 0;
pub var keep_top_at: u64 = 0;
pub var suppress_screensaver = false;
pub var have_uiaccess = false;
pub fn enforceTopmost() void {
    // UIAccess 会把两个窗口放进 ZBID_UIACCESS，高于任务管理器的
    // ZBID_SYSTEM_TOOLS，因此不存在 Z 序竞争。Win7 或
    // 令牌获取失败时，退回定时重新设置 HWND_TOPMOST。
    if (have_uiaccess) return;
    if (overlay != null) {
        const ps = prof.enter(.topmost_overlay);
        defer ps.leave();
        _ = w.SetWindowPos(overlay, top, 0, 0, 0, 0, SWP_KEEP_TOP);
    }
    if (badge != null) {
        const ps = prof.enter(.topmost_badge);
        defer ps.leave();
        _ = w.SetWindowPos(badge, top, 0, 0, 0, 0, SWP_KEEP_TOP);
    }
}
pub fn desktop() R {
    return .{ .x = w.GetSystemMetrics(76), .y = w.GetSystemMetrics(77), .w = w.GetSystemMetrics(78), .h = w.GetSystemMetrics(79) };
}
fn snapInto(r: R, dst: *Surface, ww: i32, hh: i32, purpose: CaptureKind) ?v.Image {
    if (r.w <= 0 or r.h <= 0) return null;
    const begin = qpc();
    defer {
        const duration = qpc() - begin;
        perf.captures += 1;
        perf.capture_ticks += duration;
        const pixels = @as(u64, @intCast(r.w)) * @as(u64, @intCast(r.h));
        perf.pixels += pixels;
        total_captures += 1;
        total_pixels += pixels;
        const c = &game_captures[@intFromEnum(purpose)];
        c.calls += 1;
        c.pixels += pixels;
        c.ticks += duration;
        c.max_ticks = @max(c.max_ticks, duration);
        if (diag.enabled() and millis(duration) >= 50)
            diag.log("slow_capture purpose={s} ms={d:.3} rect={any} action={d}", .{ @tagName(purpose), millis(duration), r, if (action.active) action.id else 0 });
    }
    if ((dst.dc == null or dst.width < r.w or dst.height < r.h) and !dst.ensure(ww, hh)) {
        diag.log("DIB allocation failed {d}x{d} error={d}", .{ r.w, r.h, GetLastError() });
        return null;
    }
    if (desktop_dc == null) {
        const ps = prof.enter(.desktop_dc);
        defer ps.leave();
        desktop_dc = w.GetDC(null);
    }
    if (desktop_dc == null) {
        diag.log("GetDC failed error={d}", .{GetLastError()});
        return null;
    }
    const copied = blk: {
        const ps = prof.enter(.bitblt);
        defer ps.leave();
        break :blk w.BitBlt(dst.dc, 0, 0, r.w, r.h, desktop_dc, r.x, r.y, w.SRCCOPY);
    };
    if (copied == 0) {
        diag.log("BitBlt failed rect={any} error={d}", .{ r, GetLastError() });
        _ = w.ReleaseDC(null, desktop_dc);
        desktop_dc = null;
        return null;
    }
    {
        const ps = prof.enter(.gdi_flush);
        defer ps.leave();
        _ = GdiFlush();
    }
    return .{ .r = r, .pixels = dst.pixels, .stride = @intCast(dst.width) };
}
fn snap(r: R, purpose: CaptureKind) ?v.Image {
    const small = r.w <= 512 and r.h <= 512;
    return snapInto(r, if (small) &small_capture else &capture, if (small) 512 else r.w, if (small) 512 else r.h, purpose);
}
fn transparentProbe() void {
    const ps = prof.enter(.recovery);
    defer ps.leave();
    if (no_board_overlay) {
        probe_had_marks = false;
        clean_probe = true;
        return;
    }
    if (!layer.ensure(1, 1)) return;
    @memset(layer.pixels, 0);
    layer.present(overlay, screen.x, screen.y);
    // 角标保持可见；两个窗口都不做可见性/Z 序轮换。
    probe_had_marks = geo != null and have_solution;
    clean_probe = true;
    {
        const dw = prof.enter(.dwm_flush);
        defer dw.leave();
        _ = DwmFlush();
    }
    diag.log("transparent main layer probe previously_marked={any}", .{probe_had_marks});
}
fn unionRect(a: R, b: R) R {
    const x = @min(a.x, b.x);
    const y = @min(a.y, b.y);
    return .{ .x = x, .y = y, .w = @max(a.x + a.w, b.x + b.w) - x, .h = @max(a.y + a.h, b.y + b.h) - y };
}
fn bounds(g: v.Geo) R {
    return unionRect(g.board(), unionRect(g.header(), g.face()));
}
pub fn invalidate(reason: []const u8) void {
    const ps = prof.enter(.recovery);
    defer ps.leave();
    finishAction(reason);
    perf.reacquires += 1;
    if (geo != null and have_solution and !clean_mode and !std.mem.eql(u8, reason, "game lost; restart clicked")) {
        transparentProbe();
    }
    if (geo != null) diag.log("reacquire: {s} problem={s} bad_cell={any} counter_row={d} counter_digit={d}", .{ reason, v.problem, v.bad_cell, v.counter_row, v.counter_digit });
    last_face_at = 0;
    solver.resetHistory();
    plan = .{};
    flag_cursor = 0;
    click_cursor = 0;
    geo = null;
    header_hash = 0;
    have_solution = false;
    batch_opened = false;
    pending_safe = false;
    counter_dirty = false;
    pending = null;
    expected_flag = null;
    board = .{};
    retry_at = w.GetTickCount64() + 100;
    diag.log("retry scheduled delay_ms=100 reason={s}", .{reason});
    draw_dirty = true;
}
fn click(x: i32, y: i32, right: bool) bool {
    if (quit or GetAsyncKeyState(27) < 0) {
        quit = true;
        return false;
    }
    if (!screen.contains(x, y) or w.GetSystemMetrics(0) <= 0) return false;
    const badge_rect = R{ .x = screen.x + screen.w - 152, .y = screen.y + screen.h - 48, .w = 144, .h = 40 };
    if (badge_rect.contains(x, y)) return false;
    const key = (@as(u64, @as(u32, @bitCast(x))) << 32) | @as(u64, @as(u32, @bitCast(y)));
    const entry = recent_clicks.getOrPut(key) catch {
        diag.log("click time cache allocation failed", .{});
        return false;
    };
    if (entry.found_existing) {
        const wait_scope = prof.enter(.same_coord_wait);
        defer wait_scope.leave();
        const begin = qpc();
        const until = entry.value_ptr.* + @divTrunc(qpc_frequency + 99, 100);
        while (qpc() < until) {
            if (GetAsyncKeyState(27) < 0) {
                quit = true;
                return false;
            }
            _ = SwitchToThread();
        }
        perf.interval_ticks += qpc() - begin;
    } else entry.value_ptr.* = 0;
    const begin = qpc();
    defer {
        perf.input_ticks += qpc() - begin;
    }
    const moved = blk: {
        const ps = prof.enter(.cursor);
        defer ps.leave();
        break :blk SetCursorPos(x, y);
    };
    if (moved == 0) return false;
    const events = [2]MouseEvent{ .{ .mouse = .{ .flags = if (right) 0x8 else 0x2 } }, .{ .mouse = .{ .flags = if (right) 0x10 else 0x4 } } };
    const sent = blk: {
        const ps = prof.enter(.send_input);
        defer ps.leave();
        break :blk SendInput(2, &events, @sizeOf(MouseEvent));
    };
    entry.value_ptr.* = qpc();
    if (sent != 2) {
        if (sent == 1) _ = SendInput(1, events[1..].ptr, @sizeOf(MouseEvent));
        diag.log("SendInput partial {d}/2 error={d}", .{ sent, GetLastError() });
        return false;
    }
    clicks += 1;
    if (right) {
        right_clicks += 1;
    } else if (!restart_input) {
        left_clicks += 1;
        if (first_reveal_qpc == 0) first_reveal_qpc = qpc();
    }
    if (action.active) action.sent += 1;
    return true;
}
fn clickCell(g: v.Geo, i: usize, right: bool, flag: ?u8) bool {
    const ps = prof.enter(.precheck);
    defer ps.leave();
    startAction(g, i, right, flag);
    const begin = qpc();
    perf.prechecks += 1;
    var precheck_done = false;
    defer {
        if (!precheck_done) perf.precheck_ticks += qpc() - begin;
    }
    const r = g.cell(i);
    var area = r;
    var sentinel: ?usize = null;
    var nb: [8]usize = undefined;
    for (board.nbrs(i, &nb)) |j| {
        if (board.cells[j].clue != m.covered and board.cells[j].clue != m.terminal) {
            sentinel = j;
            break;
        }
    }
    if (sentinel == null) {
        for (board.cells[0..board.n()], 0..) |c, j| {
            if (c.clue != m.covered and c.clue != m.terminal) {
                sentinel = j;
                break;
            }
        }
    }
    if (sentinel) |j| area = unionRect(area, g.cell(j));
    const local = snap(area, .precheck) orelse {
        invalidate("preclick capture failed");
        return false;
    };
    const h = v.cellHash(local, g, i) orelse {
        invalidate("preclick hash failed");
        return false;
    };
    if (h != board.cells[i].hash) {
        invalidate("target changed before click");
        return false;
    }
    if (sentinel) |j| {
        const sh = v.cellHash(local, g, j) orelse {
            invalidate("sentinel hash failed");
            return false;
        };
        if (sh != board.cells[j].hash) {
            invalidate("revealed sentinel changed before click");
            return false;
        }
    }
    perf.precheck_ticks += qpc() - begin;
    precheck_done = true;
    const x = r.x + @divTrunc(r.w, 2);
    const y = r.y + @divTrunc(r.h, 2);
    const repeat: usize = if (right) @intCast((@as(u16, flag orelse return false) + 5 - @as(u16, board.cells[i].flag)) % 5) else 1;
    if (repeat == 0) {
        finishAction("no_change");
        return false;
    }
    action.requested = repeat;
    action.precheck_ms = millis(qpc() - begin);
    for (0..repeat) |k| {
        if (!click(x, y, right)) {
            if (!quit) invalidate(if (k != 0) "partial flag cycle" else "input rejected");
            return false;
        }
    }
    pending = i;
    pending_safe = !right and have_solution and solution.mask[i] == 1;
    pending_at = w.GetTickCount64();
    pending_qpc = qpc();
    action.sent_at = pending_qpc;
    expected_flag = flag;
    return true;
}
fn choose(g: v.Geo) void {
    const ps = prof.enter(.step_control);
    defer ps.leave();
    // 首击顺序严格照 select_fast：未插旗、邻格最多、
    // 最靠近中心、再按行优先取最小下标（偶数尺寸棋盘也一样）。
    if (board.unopened() == board.n()) {
        const planned = blk: {
            const op = prof.enter(.plan);
            defer op.leave();
            break :blk s.planActions(&board, &solution, true, &plan);
        };
        if (!planned or plan.nclick == 0) {
            invalidate("opening plan unavailable");
            return;
        }
        const i: usize = @intCast(plan.clicks[0]);
        const f = board.cells[i].flag;
        if (f != 0) {
            _ = clickCell(g, i, true, 0);
        } else {
            _ = clickCell(g, i, false, null);
        }
        return;
    }
    // 每轮只用一份冻结的参考计划：先做有时限的插旗阶段，
    // 再做左键翻开；先插类型确定的旗，再插暂定旗，都按行优先。
    if (!batch_opened and w.GetTickCount64() < flag_deadline) {
        while (flag_cursor < plan.nflag) {
            const i: usize = @intCast(plan.flags[flag_cursor]);
            const target = plan.targets[flag_cursor];
            const c = board.cells[i];
            if (c.clue != m.covered or c.flag == target) {
                flag_cursor += 1;
                continue;
            }
            if (clickCell(g, i, true, target)) {
                diag.log("flag index={d} row={d} col={d} type={d} mask={d}", .{ i, i / g.w + 1, i % g.w + 1, target, solution.mask[i] });
                flag_cursor += 1;
            }
            return;
        }
    }
    flag_cursor = plan.nflag;
    while (click_cursor < plan.nclick) {
        const i: usize = @intCast(plan.clicks[click_cursor]);
        const c = board.cells[i];
        if (c.clue != m.covered) {
            click_cursor += 1;
            continue;
        }
        if (c.flag != 0) {
            _ = clickCell(g, i, true, 0);
            return;
        }
        if (clickCell(g, i, false, null)) {
            diag.log("reveal index={d} row={d} col={d} risk={d:.8} exact={any}", .{ i, i / g.w + 1, i % g.w + 1, solution.risk[i], solution.precise[i] });
            click_cursor += 1;
        }
        return;
    }
    if (plan.nclick == 0 and plan.nflag == 0) {
        invalidate("no actionable result; retry fresh recognition");
        return;
    }
    have_solution = false;
}
fn planFlags() bool {
    const ps = prof.enter(.plan);
    defer ps.leave();
    flag_cursor = 0;
    click_cursor = 0;
    if (!s.planActions(&board, &solution, false, &plan)) return false;
    const now = w.GetTickCount64();
    flag_deadline = if (plan.nclick > 0) @min(round_started + 8000, now + 800) else now + 2000;
    diag.log("plan flags={d} reveals={d} flag_budget_ms={d} type_refined={d} risk_refined={d}", .{ plan.nflag, plan.nclick, flag_deadline -| now, solution.type_refined, solution.risk_refined });
    return true;
}
fn hasSafe() bool {
    for (board.cells[0..board.n()], 0..) |c, i| {
        if (c.clue == m.covered and solution.mask[i] == 1) return true;
    }
    return false;
}
fn checkFaceImage(g: v.Geo, face_img: v.Image) bool {
    const ps = prof.enter(.face_control);
    defer ps.leave();
    const begin = qpc();
    defer {
        perf.face_reads += 1;
        perf.face_ticks += qpc() - begin;
    }
    last_face_at = w.GetTickCount64();
    const fr = g.face();
    const face = v.faceAt(face_img, g) orelse {
        invalidate("face tracking failed");
        return false;
    };
    switch (timing.classify(face)) {
        .win => {
            finishAction("win");
            reportGame("win");
            diag.log("WIN games={d} clicks={d}", .{ games, clicks });
            won = true;
            quit = true;
            return false;
        },
        .lost => {
            finishAction("lost");
            reportGame("lost");
            status = w.wstr("失败，重新开始");
            restart_input = true;
            const restarted = click(fr.x + @divTrunc(fr.w, 2), fr.y + @divTrunc(fr.h, 2), false);
            restart_input = false;
            if (restarted) {
                games += 1;
                startGame();
                invalidate("game lost; restart clicked");
                retry_at = w.GetTickCount64() + 100;
            }
            return false;
        },
        .active => {
            if (face == .down or face == .scan) {
                if (action.active) action.face_busy += 1;
            }
            return true;
        },
    }
}
fn checkFace(g: v.Geo) bool {
    const begin = qpc();
    const fr = g.face();
    const face_img = snapInto(fr, &face_capture, fr.w, fr.h, .face) orelse {
        invalidate("face capture failed");
        return false;
    };
    perf.face_ticks += qpc() - begin;
    return checkFaceImage(g, face_img);
}
// 只有卡住的动作才周期性检查一次表情，等待延迟出现的终局状态。
fn checkStalledFace(g: v.Geo) bool {
    if (timing.stalledProbeDue(w.GetTickCount64(), pending_at, last_face_at)) return checkFace(g);
    return true;
}
// Log an unresolved click at increasing milestones, not every poll.
fn tracePending(reason: []const u8, now: u64) void {
    if (!diag.enabled() or !action.active) return;
    const elapsed = now -| pending_at;
    if (elapsed < action.next_wait_report) return;
    diag.log("pending_wait action={d} reason={s} elapsed_ms={d} polls={d} unchanged={d} intermediate={d} unrecognized={d}", .{ action.id, reason, elapsed, action.polls, action.unchanged, action.intermediate, action.unrecognized });
    action.next_wait_report = if (elapsed < 250) 250 else if (elapsed < 500) 500 else if (elapsed < 1000) 1000 else elapsed + 500;
}
pub fn step() void {
    const ps = prof.enter(.step_control);
    defer ps.leave();
    const now = w.GetTickCount64();
    if (now < retry_at) return;
    if (geo == null) {
        status = w.wstr("正在寻找棋盘");
        const st = w.GetTickCount64();
        const img = snap(screen, .locate) orelse {
            retry_at = now + 500;
            diag.log("retry scheduled delay_ms=500 reason=locate capture failed", .{});
            return;
        };
        geo = v.locate(img, &board);
        scan_ms = w.GetTickCount64() - st;
        if (geo == null) {
            failed_locations += 1;
            if (diag.enabled() and failed_locations <= 3) {
                diag.log("locate failed #{d} {d}ms screen={any} probe={any} reason={s} stats={any} fractional={any}", .{ failed_locations, scan_ms, screen, clean_probe, v.stats.reason, v.stats, v.fractional_stats });
                var black: usize = 0;
                var gray: usize = 0;
                var n: usize = 0;
                var i: usize = 0;
                while (i < img.pixels.len) : (i += 64) {
                    const px = img.pixels[i] & 0xffffff;
                    if (px == 0) black += 1;
                    if (px == 0xc0c0c0) gray += 1;
                    n += 1;
                }
                diag.log("capture sample count={d} black={d} gray_c0={d}", .{ n, black, gray });
            }

            if (failed_locations == 2 and !clean_probe) {
                transparentProbe();
                draw_dirty = true;
            }
            // 如果透明探测也失败，搜索期间让大覆盖层保持全透明，
            // 免得遮住刚出现的游戏窗口；角标仍然显示搜索状态。
            retry_at = w.GetTickCount64() + 500;
            diag.log("retry scheduled delay_ms=500 reason=locate failed attempt={d} scan_ms={d}", .{ failed_locations, scan_ms });
            return;
        }
        if (clean_probe and probe_had_marks) {
            clean_mode = true;
            diag.log("located with transparent layer; conservative overlay outside grid", .{});
        }
        clean_probe = false;
        probe_had_marks = false;
        failed_locations = 0;
        header_hash = 0;
        have_solution = false;
        batch_opened = false;
        counter_dirty = false;
        full_at = now;
        draw_dirty = true;
        diag.log("located {any} counts={any} scan_ms={d} clean_mode={any}", .{ geo.?, board.counts, scan_ms, clean_mode });
        if (first_locate_qpc == 0) {
            first_locate_qpc = qpc();
            diag.log("profile first_location_ms={d:.3} already_revealed={d}", .{ millis(first_locate_qpc - game_start.at), board.n() - board.unopened() });
        }
        if (!checkFaceImage(geo.?, img)) return;
    }
    const g = geo.?;
    const st = w.GetTickCount64();
    // 先轮询目标格；终局判断不等待动画。
    if (pending) |i| {
        action.polls += 1;
        const local_begin = qpc();
        defer {
            perf.local_ticks += qpc() - local_begin;
        }
        const old = board.cells[i];
        const r = g.cell(i);
        var nb: [8]usize = undefined;
        const neighbors = board.nbrs(i, &nb);
        var area = r;
        if (expected_flag == null) {
            for (neighbors) |j| area = unionRect(area, g.cell(j));
        }
        const tile_img = snap(area, .poll) orelse {
            invalidate("tile capture failed");
            return;
        };
        const h = v.cellHash(tile_img, g, i) orelse {
            invalidate("tile hash failed");
            return;
        };
        if (h == old.hash) {
            action.unchanged += 1;
            perf.frame_polls += 1;
            if (!checkStalledFace(g)) return;
            tracePending("hash_unchanged", now);
            if (now - pending_at > 2000) invalidate("click not reflected in screenshot");
            return;
        }
        const first_changed_frame = action.first_change == 0;
        if (first_changed_frame) action.first_change = qpc();
        const cur = v.readCell(tile_img, g, i) orelse {
            action.unrecognized += 1;
            if (first_changed_frame and expected_flag == null) {
                if (!checkFace(g)) return;
            } else if (!checkStalledFace(g)) return;
            tracePending("tile_unrecognized", now);
            if (now - pending_at > 2000) {
                invalidate("clicked tile unrecognized");
            }
            return;
        };
        if (expected_flag) |f| {
            if (cur.clue != m.covered) {
                if (!checkFace(g)) return;
                invalidate("flag target was revealed");
                return;
            }
            // 合成器可能显示一次合法插旗循环的中间帧；最后一个右键事件渲染完之前，
            // 不要把整块棋盘判废。
            if (cur.flag != f) {
                action.intermediate += 1;
                if (!checkStalledFace(g)) return;
                tracePending("flag_intermediate", now);
                if (now - pending_at > 2000) invalidate("final flag state not confirmed");
                return;
            }
            board.cells[i] = cur;
            changed = 1;
            counter_dirty = true;
        } else {
            if (cur.clue == m.covered or cur.clue == m.terminal) {
                action.intermediate += 1;
                if (first_changed_frame and cur.clue == m.terminal) {
                    if (!checkFace(g)) return;
                } else if (!checkStalledFace(g)) return;
                tracePending("reveal_intermediate", now);
                if (now - pending_at > 2000) invalidate("left reveal not confirmed");
                return;
            }
            // face_scan 动画还在时也接受已确认的数字/空白格；
            // 只有终局表情能否决翻开。
            if (!checkFace(g)) return;
            const near = tile_img;
            var expand = cur.clue == m.blank;
            for (neighbors) |j| {
                const nh = v.cellHash(near, g, j) orelse {
                    invalidate("neighborhood hash failed");
                    return;
                };
                if (nh != board.cells[j].hash) expand = true;
            }
            if (expand) {
                const whole = snap(g.board(), .wave) orelse {
                    invalidate("wave capture failed");
                    return;
                };
                changed = v.wave(whole, g, &board, i) orelse {
                    invalidate("wave tile recognition failed");
                    return;
                };
            } else {
                board.cells[i] = cur;
                changed = 1;
            }
            // 同一局里新增线索不会推翻已有证明。批量动作耗尽前
            // 只使用已证明安全的步骤，绝不复用过期的风险估计。
            batch_opened = true;
            if (pending_safe and hasSafe()) {
                perf.reused += 1;
            } else {
                have_solution = false;
            }
        }
        perf.confirmed += 1;
        perf.confirm_ticks += qpc() - pending_qpc;
        action.changed = changed;
        finishAction("confirmed");
        pending = null;
        expected_flag = null;
        pending_safe = false;
        draw_dirty = true;
    }
    if (board.unopened() == board.n() and !batch_opened and pending == null) {
        status = w.wstr("首击");
        choose(g);
        return;
    }
    // 只在周期边界或一批翻开后要做新决策时审计整盘；
    // 单独插旗不改变数学模型。
    if (!have_solution or now - full_at >= 500) {
        const img = snap(bounds(g), .audit) orelse {
            invalidate("region capture failed");
            return;
        };
        if (!checkFaceImage(g, img)) return;
        const audit_begin = qpc();
        const delta = v.audit(img, g, &board) orelse {
            invalidate("periodic board validation failed");
            return;
        };
        perf.audits += 1;
        perf.audit_ticks += qpc() - audit_begin;
        if (delta > 0) {
            have_solution = false;
            draw_dirty = true;
            changed += delta;
            counter_dirty = true;
        }
        full_at = w.GetTickCount64();
        // 只有插旗/翻开可能改变计数器，或采样到的头部自行变化（例如新开一局）时，
        // 才重新读取计数器。
        const hh = v.headerHash(img, g);
        if (counter_dirty or hh != header_hash) {
            const cb = qpc();
            const ct = v.counters(img, g) orelse {
                invalidate("counter decode failed");
                return;
            };
            perf.counters += 1;
            perf.counter_ticks += qpc() - cb;
            const before = board.counts;
            if (!v.applyCounters(&board, ct)) {
                diag.log("invalid counts remaining={any} unopened={d}", .{ ct.remaining, board.unopened() });
                invalidate("counter total invalid");
                return;
            }
            if (!std.meta.eql(before, board.counts)) have_solution = false;
            header_hash = hh;
            counter_dirty = false;
        }
        scan_ms = w.GetTickCount64() - st;
        if (!have_solution) {
            round_started = st;
            status = w.wstr("局部推理中");
            const stage_trace = diag.enabled();
            if (stage_trace) cw_profile_stage_start(1);
            const sb = qpc();
            {
                const ps2 = prof.enter(.solve);
                defer ps2.leave();
                solver.solve(&board, &solution);
            }
            const elapsed = qpc() - sb;
            if (stage_trace) {
                var times: [solver_phase_names.len]f64 = undefined;
                var calls: [solver_phase_names.len]u32 = undefined;
                cw_profile_stage_read(&times, &calls);
                cw_profile_stage_start(0);
                diag.log("solver_detail wall_ms={d:.3} consistent={any} stage={d} unopened={d} inventory_known={any}", .{ millis(elapsed), solution.consistent, solution.stage, board.unopened(), board.counts != null });
                for (solver_phase_names, times, calls) |name, duration, count| {
                    if (count > 0) diag.log("solver_phase name={s} ms={d:.3} calls={d}", .{ name, duration, count });
                }
            }
            solve_ms = @intFromFloat(@round(millis(elapsed)));
            perf.solves += 1;
            perf.solve_ticks += elapsed;
            if (!solution.consistent) {
                status = w.wstr("线索矛盾，重新识别");
                invalidate("constraint contradiction");
                return;
            }
            if (!planFlags()) {
                invalidate("flag/action plan contradiction");
                return;
            }
            have_solution = true;
            batch_opened = false;
            draw_dirty = true;
            diag.log("reference stage={d} stats={any}", .{ solution.stage, solution.stages });
            var cs: [3]u64 = undefined;
            cw_count_stats(&cs);
            diag.log("solve {d}ms scan {d}ms safe={d} mines={d} unopened={d} counted={d} global_exact={any} reused_domains={d} bp_sweeps={d} count_cache={d} cutoff_cache={d} dfs_nodes={d}", .{ solve_ms, scan_ms, solution.safe, solution.mines, board.unopened(), solution.counted, solution.global_exact, solver.history_reused, solution.sweeps, cs[0], cs[1], cs[2] });
        }
    } else {
        scan_ms = w.GetTickCount64() - st;
    }
    status = w.wstr("自动游玩中");
    choose(g);
}
fn fillFrame(r: R, col: u32) void {
    layer.rect(.{ .x = r.x, .y = r.y, .w = r.w, .h = 2 }, col);
    layer.rect(.{ .x = r.x, .y = r.y + r.h - 2, .w = r.w, .h = 2 }, col);
    layer.rect(.{ .x = r.x, .y = r.y, .w = 2, .h = r.h }, col);
    layer.rect(.{ .x = r.x + r.w - 2, .y = r.y, .w = 2, .h = r.h }, col);
}
pub fn drawBadge() void {
    const ps = prof.enter(.badge);
    defer ps.leave();
    const searching = geo == null;
    if (badge_drawn and badge_searching == searching) return;
    if (!badge_layer.ensure(144, 40)) return;
    badge_drawn = true;
    badge_searching = searching;
    @memset(badge_layer.pixels, 0xb0000000);
    if (searching) {
        badge_layer.text(.{ .x = 0, .y = 0, .w = 144, .h = 23 }, w.wstr("自动游玩"), 17, true);
        badge_layer.text(.{ .x = 0, .y = 23, .w = 144, .h = 17 }, w.wstr("正在寻找棋盘"), 12, true);
    } else badge_layer.text(.{ .x = 0, .y = 0, .w = 144, .h = 40 }, w.wstr("自动游玩"), 20, true);
    badge_layer.present(badge, screen.x + screen.w - 152, screen.y + screen.h - 48);
}
pub fn draw() void {
    const ps = prof.enter(.render_cpu);
    defer ps.leave();
    const rb = qpc();
    defer {
        perf.renders += 1;
        perf.render_ticks += qpc() - rb;
    }
    if (no_board_overlay) {
        drawBadge();
        return;
    }
    var region = R{ .x = screen.x, .y = screen.y, .w = 1, .h = 1 };
    var log_x: i32 = -1;
    var show_log = false;
    if (geo) |g| {
        const r = g.board();
        region = .{ .x = r.x - 2, .y = r.y - 2, .w = r.w + 4, .h = r.h + 4 };
        log_x = r.x + r.w + 5;
        if (log_x + 238 > screen.x + screen.w) log_x = r.x - 243;
        show_log = log_x >= screen.x and log_x + 238 <= screen.x + screen.w;
        if (show_log) {
            const mini = if (clean_mode) @min(@as(i32, 18), @divTrunc(238, @as(i32, @intCast(g.w)))) * @as(i32, @intCast(g.h)) else 0;
            region = unionRect(region, .{ .x = log_x, .y = @max(screen.y, r.y), .w = 238, .h = 123 + mini });
        }
    }
    if (!layer.ensure(region.w, region.h)) return;
    @memset(layer.pixels, 0);
    if (geo) |g| {
        const r = g.board();
        const rr = R{ .x = r.x - region.x, .y = r.y - region.y, .w = r.w, .h = r.h };
        fillFrame(.{ .x = rr.x - 2, .y = rr.y - 2, .w = rr.w + 4, .h = rr.h + 4 }, 0xff39f58b);
        if (have_solution and !clean_mode) {
            for (board.cells[0..board.n()], 0..) |c, i| {
                if (c.clue != m.covered or (pending != null and pending.? == i) or (batch_opened and solution.mask[i] != 1 and solution.mask[i] & 1 != 0)) continue;
                const t = g.cell(i);
                const cr = R{ .x = t.x - region.x + 1, .y = t.y - region.y + 1, .w = t.w - 2, .h = t.h - 2 };
                const safe = solution.mask[i] == 1;
                const mine = solution.mask[i] & 1 == 0;
                layer.rect(cr, if (safe) 0x70006020 else if (mine) 0x70701010 else 0x60404000);
                var tmp: [32]u8 = undefined;
                const txt = if (safe) "0%" else if (mine) (if (m.single(solution.mask[i])) |j| switch (j) {
                    1 => "+1",
                    2 => "-1",
                    3 => if (g.mode == .hyper) "+j" else "+i",
                    4 => if (g.mode == .hyper) "-j" else "-i",
                    else => "M",
                } else "M") else if (!std.math.isFinite(solution.risk[i])) "..." else if (solution.precise[i]) (std.fmt.bufPrint(&tmp, "{d:.1}%", .{solution.risk[i] * 100}) catch "?") else std.fmt.bufPrint(&tmp, "~{d:.0}%", .{solution.risk[i] * 100}) catch "?";
                tileLabel(cr, txt, @max(8, @min(19, cr.h - 3)));
            }
        }
        const lx = log_x - region.x;
        const ly = @max(0, rr.y);
        if (show_log) {
            layer.rect(.{ .x = lx, .y = ly, .w = 238, .h = 122 }, 0xb0000000);
            layer.text(.{ .x = lx + 6, .y = ly + 2, .w = 226, .h = 24 }, status, 15, false);
            var buf: [128]u8 = undefined;
            const a = std.fmt.bufPrint(&buf, "{d}x{d}  {s}  Game {d}", .{ g.w, g.h, @tagName(g.mode), games }) catch "";
            layer.ascii(.{ .x = lx + 6, .y = ly + 26, .w = 226, .h = 19 }, a, 13, false);
            var safe_left: usize = 0;
            var mine_left: usize = 0;
            if (have_solution) {
                for (board.cells[0..board.n()], 0..) |cell, i| {
                    if (cell.clue == m.covered) {
                        if (solution.mask[i] == 1) safe_left += 1;
                        if (solution.mask[i] & 1 == 0) mine_left += 1;
                    }
                }
            }
            const b = std.fmt.bufPrint(&buf, "Safe {d}  Mine {d}  Click {d}", .{ safe_left, mine_left, clicks }) catch "";
            layer.ascii(.{ .x = lx + 6, .y = ly + 45, .w = 226, .h = 19 }, b, 13, false);
            const c = std.fmt.bufPrint(&buf, "Scan {d}ms  Solve {d}ms", .{ scan_ms, solve_ms }) catch "";
            layer.ascii(.{ .x = lx + 6, .y = ly + 64, .w = 226, .h = 19 }, c, 13, false);
            const d = std.fmt.bufPrint(&buf, "Changed {d}  ~ = estimate", .{changed}) catch "";
            layer.ascii(.{ .x = lx + 6, .y = ly + 83, .w = 226, .h = 19 }, d, 13, false);
            // 如果显卡驱动会把分层窗口也截进屏幕，就把可视化分析放到棋盘旁边，
            // 不要盖住真正的数字像素。
            if (clean_mode and have_solution) {
                const tile = @min(@as(i32, 18), @divTrunc(238, @as(i32, @intCast(g.w))));
                const sy = ly + 123;
                if (tile >= 4 and sy + tile * @as(i32, @intCast(g.h)) <= layer.height) {
                    for (board.cells[0..board.n()], 0..) |cell, i| {
                        const q = R{ .x = lx + @as(i32, @intCast(i % g.w)) * tile, .y = sy + @as(i32, @intCast(i / g.w)) * tile, .w = tile - 1, .h = tile - 1 };
                        const safe = solution.mask[i] == 1;
                        const mine = solution.mask[i] & 1 == 0;
                        const stale = batch_opened and !safe and !mine;
                        layer.rect(q, if (cell.clue != m.covered or stale) 0xb0505050 else if (safe) 0xb0209030 else if (mine) 0xb0902020 else 0xb0808000);
                        if (cell.clue == m.covered and !stale and tile >= 10 and std.math.isFinite(solution.risk[i])) {
                            var mini: [16]u8 = undefined;
                            const label = std.fmt.bufPrint(&mini, "{d:.0}", .{solution.risk[i] * 100}) catch "?";
                            tileLabel(q, label, @min(tile - 2, 12));
                        }
                    }
                }
            }
        }
    }
    // 定位棋盘期间，大覆盖层保持全透明。
    layer.present(overlay, region.x, region.y);
    drawBadge();
}
pub fn proc(hw: w.HWND, msg: u32, wp: usize, lp: isize) callconv(.c) isize {
    switch (msg) {
        0x0240 => { // WM_TOUCH：Win7+ 触摸框架只把它投递给小角标。
            if (hw == badge) {
                _ = CloseTouchInputHandle(@ptrFromInt(@as(usize, @bitCast(lp))));
                quit = true;
                return 0;
            }
        },
        0x0201 => {
            if (hw == badge) { // 触摸升级成的鼠标消息，用 MI_WP_SIGNATURE 识别。
                const info: usize = @bitCast(GetMessageExtraInfo());
                if (info & 0xffffff80 == 0xff515700 and info & 0x80 != 0) quit = true;
                return 0;
            }
        },
        0x0084 => {
            if (hw == overlay) return -1;
        }, // 让鼠标事件穿透覆盖层
        0x0021 => return 3, // 不激活窗口
        0x0010 => return 0, // 只响应显式 Esc 或触摸停止，不响应普通关闭
        else => {},
    }
    return w.DefWindowProcW(hw, msg, wp, lp);
}
