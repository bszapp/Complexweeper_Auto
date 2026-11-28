// Native-pixel fast path and fractional desktop lattice recognition.
// No HWND lookup, process memory or random seed.
const prof = @import("../common/profile.zig");
const m = @import("../solver/model.zig");
const a = @import("sprites.zig");
const frac = @import("fractional.zig");
fn fi(x: f64) i32 {
    return @intFromFloat(@floor(x));
}
fn ci(x: f64) i32 {
    return @intFromFloat(@ceil(x));
}
fn rectF(x: f64, y: f64, w: f64, h: f64) Rect {
    const xx = fi(x);
    const yy = fi(y);
    return .{ .x = xx, .y = yy, .w = ci(x + w) - xx, .h = ci(y + h) - yy };
}
fn cImage(img: Image) frac.Image {
    return .{ .p = img.pixels.ptr, .x = img.r.x, .y = img.r.y, .w = img.r.w, .h = img.r.h, .stride = @intCast(img.stride) };
}
pub const Rect = struct {
    x: i32,
    y: i32,
    w: i32,
    h: i32,
    pub fn contains(self: Rect, x: i32, y: i32) bool {
        return x >= self.x and y >= self.y and x < self.x + self.w and y < self.y + self.h;
    }
};
pub const Image = struct {
    r: Rect,
    pixels: []const u32,
    stride: usize,
    pub fn at(self: Image, x: i32, y: i32) u32 {
        if (!self.r.contains(x, y)) return 0x1000000;
        return self.pixels[@as(usize, @intCast(y - self.r.y)) * self.stride + @as(usize, @intCast(x - self.r.x))] & 0xffffff;
    }
    pub fn fits(self: Image, r: Rect) bool {
        return r.w > 0 and r.h > 0 and self.r.contains(r.x, r.y) and self.r.contains(r.x + r.w - 1, r.y + r.h - 1);
    }
};
pub const Geo = struct {
    x: i32,
    y: i32,
    z: i32,
    w: usize,
    h: usize,
    theme: u8,
    mode: m.Mode,
    // anchor is the first counter's flag, not a game window.
    ax: i32,
    ay: i32,
    fx: i32,
    fy: i32,
    fractional: ?frac.Geo = null,
    pub fn board(self: Geo) Rect {
        if (self.fractional) |q| return rectF(q.x, q.y, q.sx * @as(f64, @floatFromInt(q.w)), q.sy * @as(f64, @floatFromInt(q.h)));
        return .{ .x = self.x, .y = self.y, .w = @as(i32, @intCast(self.w)) * 16 * self.z, .h = @as(i32, @intCast(self.h)) * 16 * self.z };
    }
    pub fn cell(self: Geo, i: usize) Rect {
        if (self.fractional) |q| return rectF(q.x + q.sx * @as(f64, @floatFromInt(i % self.w)), q.y + q.sy * @as(f64, @floatFromInt(i / self.w)), q.sx, q.sy);
        return .{ .x = self.x + @as(i32, @intCast(i % self.w)) * 16 * self.z, .y = self.y + @as(i32, @intCast(i / self.w)) * 16 * self.z, .w = 16 * self.z, .h = 16 * self.z };
    }
    pub fn header(self: Geo) Rect {
        if (self.fractional) |q| {
            const sx = q.sx / 16;
            const sy = q.sy / 16;
            const x = q.ax - 3 * sx;
            return rectF(x, q.ay - 8 * sy, @max(q.fx + 26 * sx, q.ax + 90 * sx) - x, 118 * sy);
        }
        return .{ .x = self.ax, .y = self.ay - 5 * self.z, .w = @max(self.fx + 24 * self.z, self.ax + 86 * self.z) - self.ax, .h = 112 * self.z };
    }
    pub fn face(self: Geo) Rect {
        if (self.fractional) |q| return rectF(q.fx, q.fy, 24 * q.sx / 16, 24 * q.sy / 16);
        return .{ .x = self.fx, .y = self.fy, .w = 24 * self.z, .h = 24 * self.z };
    }
};
// Only updated by the recognition thread; detailed failure stage for diagnostics.
pub const LocateStats = struct {
    rare_hits: usize = 0,
    first_flag: usize = 0,
    column: usize = 0,
    counter_ok: usize = 0,
    face_ok: usize = 0,
    row_ok: usize = 0,
    board_ok: usize = 0,
    totals_ok: usize = 0,
    ax: i32 = 0,
    ay: i32 = 0,
    z: i32 = 0,
    theme: u8 = 0,
    mode: m.Mode = .complex,
    candidate_w: usize = 0,
    candidate_h: usize = 0,
    bad_cell: ?usize = null,
    counter_row: usize = 0,
    counter_digit: usize = 0,
    reason: []const u8 = "no first flag",
};
pub var stats: LocateStats = .{};
pub var fractional_stats: frac.Stats = .{};
pub var problem: []const u8 = "none";
pub var bad_cell: ?usize = null;
pub var counter_row: usize = 0;
pub var counter_digit: usize = 0;
fn colorNear(x: u32, y: u32) bool {
    if (x > 0xffffff or y > 0xffffff) return false;
    inline for (.{ 0, 8, 16 }) |shift| {
        const a1: i32 = @intCast((x >> shift) & 255);
        const b1: i32 = @intCast((y >> shift) & 255);
        if (@abs(a1 - b1) > 8) return false;
    }
    return true;
}
fn rgb(p: []const u8) u32 {
    return (@as(u32, p[0]) << 16) | (@as(u32, p[1]) << 8) | p[2];
}
fn mix(h: u64, v: u32) u64 {
    return (h ^ v) *% 1099511628211;
}
fn hashTemplate(p: []const u8) u64 {
    var h: u64 = 14695981039346656037;
    var i: usize = 0;
    while (i < p.len) : (i += 3) h = mix(h, rgb(p[i..][0..3]));
    return h;
}
fn hashImage(img: Image, r: Rect, z: i32) u64 {
    var h: u64 = 14695981039346656037;
    var y: i32 = 0;
    while (y < 16) : (y += 1) {
        var x: i32 = 0;
        while (x < 16) : (x += 1) h = mix(h, img.at(r.x + x * z + @divTrunc(z, 2), r.y + y * z + @divTrunc(z, 2)));
    }
    return h;
}
fn match(img: Image, x: i32, y: i32, z: i32, p: []const u8, w: i32, h: i32) bool {
    if (!img.fits(.{ .x = x, .y = y, .w = w * z, .h = h * z })) return false;
    const samples = [6][2]i32{ .{ 0, 0 }, .{ w - 1, h - 1 }, .{ @divTrunc(w, 2), @divTrunc(h, 2) }, .{ @divTrunc(w, 3), @divTrunc(h, 3) }, .{ w - 3, 3 }, .{ 3, h - 3 } };
    for (samples) |q| {
        const i: usize = @intCast((q[1] * w + q[0]) * 3);
        if (!colorNear(img.at(x + q[0] * z + @divTrunc(z, 2), y + q[1] * z + @divTrunc(z, 2)), rgb(p[i..][0..3]))) return false;
    }
    var yy: i32 = 0;
    while (yy < h) : (yy += 1) {
        var xx: i32 = 0;
        while (xx < w) : (xx += 1) {
            const i: usize = @intCast((yy * w + xx) * 3);
            if (!colorNear(img.at(x + xx * z + @divTrunc(z, 2), y + yy * z + @divTrunc(z, 2)), rgb(p[i..][0..3]))) return false;
        }
    }
    return true;
}
// Center sampling is fast but leaves a +/- one physical pixel ambiguity at
// integer zoom. Verify the full expanded first flag before deriving geometry.
fn matchAnchor(img: Image, x: i32, y: i32, z: i32, p: []const u8) bool {
    if (!match(img, x, y, z, p, 16, 16)) return false;
    if (z == 1) return true;
    var yy: i32 = 0;
    while (yy < 16 * z) : (yy += 1) {
        var xx: i32 = 0;
        while (xx < 16 * z) : (xx += 1) {
            const i: usize = @intCast((@divTrunc(yy, z) * 16 + @divTrunc(xx, z)) * 3);
            if (!colorNear(img.at(x + xx, y + yy), rgb(p[i..][0..3]))) return false;
        }
    }
    return true;
}
var hashes: [a.tiles.len]u64 = undefined;
var initialized = false;
fn init() void {
    if (initialized) return;
    for (a.tiles, 0..) |t, i| hashes[i] = hashTemplate(a.tile_bytes[t.offset..][0..768]);
    initialized = true;
}
fn toCell(t: a.Tile, h: u64) m.Cell {
    return .{ .clue = switch (t.kind) {
        .covered => m.covered,
        .blank => m.blank,
        .number => t.value,
        .terminal => m.terminal,
    }, .flag = if (t.kind == .covered) @intCast(t.value) else 0, .hash = h };
}
pub fn readCell(img: Image, g: Geo, i: usize) ?m.Cell {
    const ps = prof.enter(.cell_match);
    defer ps.leave();
    if (g.fractional) |q| {
        var c: frac.Cell = undefined;
        const im = cImage(img);
        if (frac.cw_fractional_cell(&im, &q, @intCast(i), &c) == 0) return null;
        return .{ .clue = @intCast(c.clue), .flag = @intCast(c.flag), .hash = c.hash };
    }
    init();
    const r = g.cell(i);
    if (!img.fits(r)) return null;
    const h = hashImage(img, r, g.z);
    var result: ?m.Cell = null;
    for (a.tiles, 0..) |t, j| {
        if (hashes[j] != h or t.theme != g.theme or (t.mode != 2 and t.mode != @intFromEnum(g.mode))) continue;
        if (!match(img, r.x, r.y, g.z, a.tile_bytes[t.offset..][0..768], 16, 16)) continue;
        const c = toCell(t, h);
        if (result) |old| {
            if (old.clue != c.clue or old.flag != c.flag) return null;
        }
        result = c;
    }
    if (result != null) return result;
    // Quantized/16-bit desktops can round individual RGB values. Accept only
    // a unique semantic match under the bounded per-channel tolerance.
    for (a.tiles) |t| {
        if (t.theme != g.theme or (t.mode != 2 and t.mode != @intFromEnum(g.mode))) continue;
        if (!match(img, r.x, r.y, g.z, a.tile_bytes[t.offset..][0..768], 16, 16)) continue;
        const c = toCell(t, h);
        if (result) |old| {
            if (old.clue != c.clue or old.flag != c.flag) return null;
        }
        result = c;
    }
    return result;
}
fn flagTile(theme: u8, mode: m.Mode, t: i16) ?a.Tile {
    for (a.tiles) |v| {
        if (v.theme == theme and v.kind == .covered and v.value == t and (v.mode == 2 or v.mode == @intFromEnum(mode))) return v;
    }
    return null;
}
fn flagAt(img: Image, x: i32, y: i32, z: i32, theme: u8, mode: m.Mode, t: i16) bool {
    const v = flagTile(theme, mode, t) orelse return false;
    return match(img, x, y, z, a.tile_bytes[v.offset..][0..768], 16, 16);
}
pub fn faceAt(img: Image, g: Geo) ?a.FaceState {
    const ps = prof.enter(.face_match);
    defer ps.leave();
    if (g.fractional) |q| {
        const im = cImage(img);
        const result = frac.cw_fractional_face(&im, &q);
        if (result < 0 or result > 4) return null;
        return @as(a.FaceState, @enumFromInt(result));
    }
    for (a.faces) |f| {
        if (f.theme == g.theme and match(img, g.fx, g.fy, g.z, a.face_bytes[f.offset..][0..1728], 24, 24)) return f.state;
    }
    return null;
}
fn ledAt(img: Image, x: i32, y: i32, z: i32, theme: u8) ?u8 {
    if (!img.fits(.{ .x = x, .y = y, .w = 13 * z, .h = 23 * z })) return null;
    var best: usize = 300;
    var value: u8 = 0;
    var tie = false;
    for (a.leds) |v| {
        if (v.theme != theme) continue;
        var err: usize = 0;
        for (0..299) |i| {
            const xx: i32 = @intCast(i % 13);
            const yy: i32 = @intCast(i / 13);
            const p = img.at(x + xx * z + @divTrunc(z, 2), y + yy * z + @divTrunc(z, 2));
            const actual = (p >> 16) & 255;
            const expected = a.led_bytes[v.offset + i];
            if (!colorNear(actual, expected)) err += 1;
        }
        if (err < best) {
            best = err;
            value = v.value;
            tie = false;
        } else if (err == best) tie = true;
    }
    return if (best <= 2 and !tie) value else null;
}
pub const Counter = struct { remaining: [4]i32, all_blank: bool, width: i32 };
pub fn counters(img: Image, g: Geo) ?Counter {
    const ps = prof.enter(.counter_decode);
    defer ps.leave();
    if (g.fractional) |q| {
        const im = cImage(img);
        var c: frac.Counter = undefined;
        problem = "fractional counter flags or LED confidence";
        if (frac.cw_fractional_counters(&im, &q, &c) == 0) return null;
        problem = "none";
        return .{ .remaining = c.remaining, .all_blank = c.blank != 0, .width = c.width };
    }
    problem = "counter flag column";
    counter_row = 0;
    counter_digit = 0;
    var c = Counter{ .remaining = .{ 0, 0, 0, 0 }, .all_blank = true, .width = 72 * g.z };
    var blank_rows: usize = 0;
    for (0..4) |t| {
        counter_row = t;
        counter_digit = 0;
        problem = "counter flag column";
        if (!flagAt(img, g.ax, g.ay + @as(i32, @intCast(t)) * 28 * g.z, g.z, g.theme, g.mode, @intCast(t + 1))) return null;
        const x = g.ax + 17 * g.z;
        const y = g.ay + @as(i32, @intCast(t)) * 28 * g.z - 5 * g.z + @divTrunc(3 * g.z, 2);
        // valueDigits uses 4 real digits, 3 imaginary, one extra position on overflow.
        const imag = t >= 2;
        const base: usize = if (imag) 3 else 4;
        var buf: [5]u8 = undefined;
        var n = base;
        problem = "counter LED digit";
        for (0..base) |k| {
            counter_digit = k;
            buf[k] = ledAt(img, x + @as(i32, @intCast(k)) * 13 * g.z, y, g.z, g.theme) orelse return null;
        }
        counter_digit = base;
        problem = "counter LED unit or format";
        if (imag) {
            const unit = ledAt(img, x + @as(i32, @intCast(base)) * 13 * g.z, y, g.z, g.theme) orelse return null;
            const want: u8 = if (g.mode == .hyper) 'j' else 'i';
            if (unit != '_' and unit != want) {
                if (unit < '0' or unit > '9') return null;
                buf[base] = unit;
                n += 1;
                if (ledAt(img, x + @as(i32, @intCast(n)) * 13 * g.z, y, g.z, g.theme) != want) return null;
                c.width = 85 * g.z;
            }
            if ((unit == '_') != (buf[0] == '_')) return null;
        }
        if (!imag and buf[0] == '-') {
            if (ledAt(img, x + 4 * 13 * g.z, y, g.z, g.theme)) |extra| {
                if (extra >= '0' and extra <= '9') {
                    buf[4] = extra;
                    n = 5;
                    c.width = 85 * g.z;
                }
            }
        }
        if (buf[0] == '_') {
            for (buf[0..n]) |ch| {
                if (ch != '_') return null;
            }
            blank_rows += 1;
            continue;
        }
        c.all_blank = false;
        var val: i32 = 0;
        var negative = false;
        for (buf[0..n], 0..) |ch, k| {
            if (k == 0 and ch == '-') {
                negative = true;
                continue;
            }
            if (ch < '0' or ch > '9') return null;
            val = val * 10 + ch - '0';
        }
        if (negative) val = -val;
        c.remaining[t] = if (t % 2 == 1) -val else val;
    }
    if (blank_rows != 0 and blank_rows != 4) return null;
    problem = "none";
    return c;
}
pub fn applyCounters(b: *m.Board, c: Counter) bool {
    const ps = prof.enter(.counter_apply);
    defer ps.leave();
    if (c.all_blank) {
        b.counts = null;
        return b.unopened() == b.n();
    }
    var counts = c.remaining;
    for (b.cells[0..b.n()]) |cell| {
        if (cell.flag > 0 and cell.flag <= 4) counts[cell.flag - 1] += 1;
    }
    var n: usize = 0;
    var out: [4]usize = undefined;
    for (counts, 0..) |v, k| {
        if (v < 0) return false;
        out[k] = @intCast(v);
        n += out[k];
    }
    if (n > b.unopened() or n == 0) return false;
    b.counts = out;
    return true;
}
fn geoFromAnchor(ax: i32, ay: i32, z: i32, theme: u8, mode: m.Mode, w: usize, h: usize, width: i32) Geo {
    const bw = @as(i32, @intCast(w)) * 16 * z + 6 * z;
    const inner = @max(bw, 174 * z);
    const hx = ax - 6 * z;
    const x = hx + 3 * z + @divTrunc(inner - bw, 2);
    const y = ay + 119 * z;
    const tx = hx + inner - 4 * z - 54 * z;
    const size = 24 * z;
    var fx = hx + @divTrunc(inner, 2) - @divTrunc(size, 2);
    fx = @max(fx, ax - 2 * z + width + 6 * z);
    fx = @min(fx, tx - 6 * z - size);
    fx = @max(fx, hx);
    fx -= 2;
    const fy = ay + 38 * z - 2;
    return .{ .x = x, .y = y, .z = z, .w = w, .h = h, .theme = theme, .mode = mode, .ax = ax, .ay = ay, .fx = fx, .fy = fy };
}
pub fn scan(img: Image, g: Geo, b: *m.Board) bool {
    b.w = g.w;
    b.h = g.h;
    b.mode = g.mode;
    bad_cell = null;
    for (0..b.n()) |i| b.cells[i] = readCell(img, g, i) orelse {
        bad_cell = i;
        return false;
    };
    return true;
}
fn tryAnchor(img: Image, ax: i32, ay: i32, z: i32, theme: u8, mode: m.Mode, b: *m.Board) ?Geo {
    if (!flagAt(img, ax, ay + 28 * z, z, theme, mode, 2) or !flagAt(img, ax, ay + 56 * z, z, theme, mode, 3) or !flagAt(img, ax, ay + 84 * z, z, theme, mode, 4)) return null;
    stats.column += 1;
    stats.ax = ax;
    stats.ay = ay;
    stats.z = z;
    stats.theme = theme;
    stats.mode = mode;
    stats.reason = "counter rejected";
    const probe = geoFromAnchor(ax, ay, z, theme, mode, 9, 9, 72 * z);
    const ct = counters(img, probe) orelse {
        stats.reason = problem;
        stats.counter_row = counter_row;
        stats.counter_digit = counter_digit;
        return null;
    };
    stats.counter_ok += 1;
    stats.reason = "face or board geometry not matched";
    // Original header and grid geometry; use board row run first to avoid
    // rechecking the same centered face for all impossible board dimensions.
    var ww: usize = 5;
    while (ww <= m.max_w) : (ww += 1) {
        var g = geoFromAnchor(ax, ay, z, theme, mode, ww, 5, ct.width);
        if (!img.fits(g.board())) continue;
        if (readCell(img, g, 0) == null) continue;
        var row: usize = 1;
        while (row < ww) : (row += 1) {
            if (readCell(img, g, row) == null) break;
        }
        if (row != ww) continue;
        if (ww < m.max_w) {
            var q = g;
            q.w = ww + 1;
            if (readCell(img, q, ww) != null) continue;
        }
        stats.row_ok += 1;
        stats.candidate_w = ww;
        stats.reason = "first row matched, face not matched";
        // Allow a small face-only nudge for original builds with different
        // optical centering; never move the grid or accept an unverified face.
        var found_face = faceAt(img, g);
        if (found_face == null) {
            const fx = g.fx;
            const fy = g.fy;
            search_face: for (0..5) |dy| {
                for (0..5) |dx| {
                    g.fx = fx + @as(i32, @intCast(dx)) - 2;
                    g.fy = fy + @as(i32, @intCast(dy)) - 2;
                    if (faceAt(img, g)) |state| {
                        found_face = state;
                        break :search_face;
                    }
                }
            }
        }
        const state = found_face orelse continue;
        stats.face_ok += 1;
        stats.reason = "board column or cell not matched";
        var hh: usize = 0;
        while (hh < m.max_h) : (hh += 1) {
            g.h = hh + 1;
            if (readCell(img, g, hh * ww) == null) break;
        }
        if (hh < 5) continue;
        g.h = hh;
        stats.candidate_h = hh;
        if (!img.fits(g.board()) or !scan(img, g, b)) {
            stats.bad_cell = bad_cell;
            continue;
        }
        stats.board_ok += 1;
        stats.reason = "counter totals contradict grid";
        if (state != .dead and state != .win and !applyCounters(b, ct)) continue;
        stats.totals_ok += 1;
        stats.reason = "ok";
        return g;
    }
    return null;
}
fn locateExact(img: Image, b: *m.Board) ?Geo {
    const ps = prof.enter(.locate_integer);
    defer ps.leave();
    init();
    stats = .{};
    // Find rare inner flag color first, then verify the full four-counter column.
    for (1..4) |zz| {
        const z: i32 = @intCast(zz);
        for (0..2) |tt| {
            const theme: u8 = @intCast(tt);
            const v = flagTile(theme, .complex, 1) orelse continue;
            const p = a.tile_bytes[v.offset..][0..768];
            var best: usize = 0;
            var least: usize = 257;
            for (0..256) |i| {
                const val = rgb(p[i * 3 ..][0..3]);
                var count: usize = 0;
                for (0..256) |j| {
                    if (rgb(p[j * 3 ..][0..3]) == val) count += 1;
                }
                if (count < least) {
                    least = count;
                    best = i;
                }
            }
            const sx = @as(i32, @intCast(best % 16)) * z + @divTrunc(z, 2);
            const sy = @as(i32, @intCast(best / 16)) * z + @divTrunc(z, 2);
            const target = rgb(p[best * 3 ..][0..3]);
            var yy = img.r.y + sy;
            while (yy < img.r.y + img.r.h - 100 * z) : (yy += 1) {
                var xx = img.r.x + sx;
                while (xx < img.r.x + img.r.w) : (xx += 1) {
                    if (!colorNear(img.at(xx, yy), target)) continue;
                    stats.rare_hits += 1;
                    const ax = xx - sx;
                    const ay = yy - sy;
                    if (!matchAnchor(img, ax, ay, z, p)) continue;
                    stats.first_flag += 1;
                    if (stats.column == 0) stats.reason = "first flag matched, no complete counter column";
                    if (tryAnchor(img, ax, ay, z, theme, .complex, b)) |g| return g;
                    if (tryAnchor(img, ax, ay, z, theme, .hyper, b)) |g| return g;
                }
            }
        }
    }
    return null;
}
pub fn locateFractional(img: Image, b: *m.Board) ?Geo {
    const ps = prof.enter(.locate_fractional);
    defer ps.leave();
    const im = cImage(img);
    var q: frac.Geo = undefined;
    var cells: [m.max_cells]frac.Cell = undefined;
    var ct: frac.Counter = undefined;
    fractional_stats = .{};
    if (frac.cw_fractional_locate(&im, &q, &cells, &ct, &fractional_stats) == 0) return null;
    if (q.w < 5 or q.h < 5 or q.w > m.max_w or q.h > m.max_h or q.mode < 0 or q.mode > 1 or q.theme < 0 or q.theme > 1) return null;
    const g = Geo{ .x = fi(q.x), .y = fi(q.y), .z = @max(1, @as(i32, @intFromFloat(@round(q.sx / 16)))), .w = @intCast(q.w), .h = @intCast(q.h), .theme = @intCast(q.theme), .mode = @enumFromInt(q.mode), .ax = fi(q.ax), .ay = fi(q.ay), .fx = fi(q.fx), .fy = fi(q.fy), .fractional = q };
    b.* = .{};
    b.w = g.w;
    b.h = g.h;
    b.mode = g.mode;
    for (0..b.n()) |i| b.cells[i] = .{ .clue = @intCast(cells[i].clue), .flag = @intCast(cells[i].flag), .hash = cells[i].hash };
    const counter = Counter{ .remaining = ct.remaining, .all_blank = ct.blank != 0, .width = ct.width };
    const face = faceAt(img, g) orelse return null;
    if (face != .dead and face != .win and !applyCounters(b, counter)) return null;
    return g;
}
pub fn locate(img: Image, b: *m.Board) ?Geo {
    const ps = prof.enter(.locate);
    defer ps.leave();
    if (locateFractional(img, b)) |g| {
        stats = .{ .reason = "fractional lattice accepted" };
        return g;
    }
    return locateExact(img, b);
}
// Hash a sampled sprite before invoking the full matcher. The full-grid audit
// observes each cell cheaply; matching work is limited to actual changes.
pub fn cellHash(img: Image, g: Geo, i: usize) ?u64 {
    const ps = prof.enter(.cell_hash);
    defer ps.leave();
    if (g.fractional) |q| {
        const im = cImage(img);
        const h = frac.cw_fractional_hash(&im, &q, @intCast(i));
        return if (h == 0) null else h;
    }
    const r = g.cell(i);
    if (!img.fits(r)) return null;
    return hashImage(img, r, g.z);
}
// Hash the complete small counter-column region (including LEDs), not the timer.
pub fn headerHash(img: Image, g: Geo) u64 {
    const ps = prof.enter(.header_hash);
    defer ps.leave();
    const r = if (g.fractional) |q| rectF(q.ax - 2 * q.sx / 16, q.ay - 6 * q.sy / 16, 89 * q.sx / 16, 113 * q.sy / 16) else Rect{ .x = g.ax, .y = g.ay - 5 * g.z, .w = 86 * g.z, .h = 111 * g.z };
    var h: u64 = 14695981039346656037;
    var y = r.y;
    while (y < r.y + r.h) : (y += 1) {
        var x = r.x;
        while (x < r.x + r.w) : (x += 1) {
            h = mix(h, img.at(x, y));
        }
    }
    return h;
}
pub fn audit(img: Image, g: Geo, b: *m.Board) ?usize {
    const ps = prof.enter(.audit);
    defer ps.leave();
    var changed: usize = 0;
    bad_cell = null;
    for (0..b.n()) |i| {
        const h = cellHash(img, g, i) orelse {
            bad_cell = i;
            return null;
        };
        if (h == b.cells[i].hash) continue;
        const c = readCell(img, g, i) orelse {
            bad_cell = i;
            return null;
        };
        b.cells[i] = c;
        changed += 1;
    }
    return changed;
}
// A single exact scan of the changed neighborhood propagates through changed cells only.
pub fn wave(img: Image, g: Geo, b: *m.Board, start: usize) ?usize {
    const ps = prof.enter(.wave);
    defer ps.leave();
    var seen: [m.max_cells]bool = [_]bool{false} ** m.max_cells;
    var queue: [m.max_cells]usize = undefined;
    var tail: usize = 1;
    var head: usize = 0;
    var count: usize = 0;
    queue[0] = start;
    seen[start] = true;
    while (head < tail) : (head += 1) {
        const i = queue[head];
        const h = cellHash(img, g, i) orelse {
            bad_cell = i;
            return null;
        };
        if (h == b.cells[i].hash and i != start) continue;
        if (h != b.cells[i].hash) {
            const cell = readCell(img, g, i) orelse {
                bad_cell = i;
                return null;
            };
            b.cells[i] = cell;
            count += 1;
        }
        var nb: [8]usize = undefined;
        for (b.nbrs(i, &nb)) |j| {
            if (!seen[j]) {
                seen[j] = true;
                queue[tail] = j;
                tail += 1;
            }
        }
    }
    return count;
}
