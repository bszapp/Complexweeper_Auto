// Exclusive QPC accounting. Nested scopes pause their parent, so the sum
// of all buckets equals elapsed wall time. No per-poll disk writes.
const w = @import("../core/win32.zig");
pub const Kind = enum(u8) {
    other, startup, message_pump, desktop_check, step_control, precheck,
    dib_alloc, desktop_dc, bitblt, gdi_flush, locate, locate_fractional, locate_integer,
    cell_hash, cell_match, header_hash, wave, audit, counter_decode, counter_apply,
    face_match, face_control, solve, plan, same_coord_wait, cursor, send_input,
    render_cpu, render_text, render_present, badge, dwm_flush, retry_idle, yield_thread,
    recovery, failure_dump, topmost_overlay, topmost_badge, log_format, log_io, cleanup, end,
};
pub const count = @intFromEnum(Kind.end);
pub const Snapshot = struct {
    at: i64 = 0,
    ticks: [count]i64 = [_]i64{0} ** count,
    calls: [count]u64 = [_]u64{0} ** count,
    pub fn elapsed(self: Snapshot, before: Snapshot) f64 { return ms(self.at - before.at); }
    pub fn time(self: Snapshot, before: Snapshot, k: Kind) f64 { const i = @intFromEnum(k); return ms(self.ticks[i] - before.ticks[i]); }
    pub fn num(self: Snapshot, before: Snapshot, k: Kind) u64 { const i = @intFromEnum(k); return self.calls[i] - before.calls[i]; }
};
var frequency: i64 = 0;
var state: Snapshot = .{};
var active: Kind = .other;
var enabled = false;
pub fn now() i64 { var t: i64 = 0; _ = w.QueryPerformanceCounter(&t); return t; }
pub fn ms(ticks: i64) f64 { return @as(f64, @floatFromInt(ticks)) * 1000.0 / @as(f64, @floatFromInt(@max(frequency, 1))); }
pub fn init(freq: i64) void { frequency = freq; state = .{}; active = .other; state.at = now(); enabled = freq > 0; }
fn account(t: i64) void { if (!enabled) return; state.ticks[@intFromEnum(active)] += t - state.at; state.at = t; }
pub fn snap() Snapshot { account(now()); return state; }
pub const Scope = struct {
    previous: Kind,
    on: bool,
    pub fn leave(self: Scope) void { if (!self.on) return; account(now()); active = self.previous; }
};
pub fn enter(k: Kind) Scope {
    const previous = active;
    if (enabled) { account(now()); active = k; state.calls[@intFromEnum(k)] += 1; }
    return .{ .previous = previous, .on = enabled };
}
