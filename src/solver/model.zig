const std = @import("std");
pub const max_w = 40;
pub const max_h = 30;
pub const max_cells = max_w * max_h;
pub const Mode = enum(u8) { complex = 0, hyper = 1 };
pub const Cell = struct {
    // -101 = covered, -100 = genuinely empty, -102 = terminal sprite, other = displayed squared clue.
    clue: i16 = covered,
    flag: u8 = 0,
    hash: u64 = 0,
};
pub const covered: i16 = -101;
pub const blank: i16 = -100;
pub const terminal: i16 = -102;
pub const Vec = [2]i32;
pub const vectors = [5]Vec{ .{0,0}, .{1,0}, .{-1,0}, .{0,1}, .{0,-1} };
pub const Board = struct {
    w: usize = 0, h: usize = 0,
    mode: Mode = .complex,
    cells: [max_cells]Cell = [_]Cell{.{}} ** max_cells,
    counts: ?[4]usize = null,
    pub fn n(self: *const Board) usize { return self.w * self.h; }
    pub fn nbrs(self: *const Board, i: usize, out: *[8]usize) []const usize {
        const x: i32 = @intCast(i % self.w);
        const y: i32 = @intCast(i / self.w);
        var k: usize = 0;
        var dy: i32 = -1;
        while (dy <= 1) : (dy += 1) {
            var dx: i32 = -1;
            while (dx <= 1) : (dx += 1) {
                if (dx == 0 and dy == 0) continue;
                const xx = x + dx; const yy = y + dy;
                if (xx < 0 or yy < 0 or xx >= @as(i32,@intCast(self.w)) or yy >= @as(i32,@intCast(self.h))) continue;
                out[k] = @as(usize,@intCast(yy))*self.w + @as(usize,@intCast(xx));
                k += 1;
            }
        }
        return out[0..k];
    }
    pub fn unopened(self: *const Board) usize {
        var count: usize = 0;
        for (self.cells[0..self.n()]) |c| { if (c.clue == covered) count += 1; }
        return count;
    }
    pub fn mineTotal(self: *const Board) ?usize {
        const v = self.counts orelse return null;
        return v[0]+v[1]+v[2]+v[3];
    }
};
pub fn allowed(mode: Mode, clue: i16, x: i32, y: i32, nonzero: bool) bool {
    if (clue == blank) return !nonzero;
    if (!nonzero) return false; // a visible zero differs from the blank tile
    return x*x + (if (mode == .complex) y*y else -y*y) == clue;
}
pub fn bit(t: usize) u8 { return @as(u8,1) << @as(u3,@intCast(t)); }
pub fn has(mask: u8, t: usize) bool { return (mask & bit(t)) != 0; }
pub fn single(mask: u8) ?usize { return if (@popCount(mask)==1) @as(usize,@ctz(mask)) else null; }
