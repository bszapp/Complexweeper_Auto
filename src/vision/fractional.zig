// C ABI for the independently regression-tested native lattice matcher.
pub const Image = extern struct {
    p: [*]const u32,
    x: i32,
    y: i32,
    w: i32,
    h: i32,
    stride: i32,
};
pub const Geo = extern struct {
    x: f64,
    y: f64,
    sx: f64,
    sy: f64,
    ax: f64,
    ay: f64,
    fx: f64,
    fy: f64,
    w: i32,
    h: i32,
    theme: i32,
    mode: i32,
};
pub const Cell = extern struct {
    clue: i32,
    flag: i32,
    hash: u64,
    err: f64,
    margin: f64,
};
pub const Counter = extern struct {
    remaining: [4]i32,
    blank: i32,
    width: i32,
};
pub const Stats = extern struct {
    components: i32 = 0,
    groups: i32 = 0,
    grid: i32 = 0,
    flags: i32 = 0,
    led: i32 = 0,
    face: i32 = 0,
    board: i32 = 0,
    best_error: f64 = 0,
};
pub extern fn cw_fractional_locate(*const Image, *Geo, [*]Cell, *Counter, *Stats) c_int;
pub extern fn cw_fractional_cell(*const Image, *const Geo, c_int, *Cell) c_int;
pub extern fn cw_fractional_hash(*const Image, *const Geo, c_int) u64;
pub extern fn cw_fractional_face(*const Image, *const Geo) c_int;
pub extern fn cw_fractional_counters(*const Image, *const Geo, *Counter) c_int;
