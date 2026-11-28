// Minimal Win32 surface used by the automation binary.
// Declarations are kept to the entry points and structures the program calls.
const std = @import("std");

// Opaque handles are all pointer-sized on x64.
pub const HANDLE = ?*anyopaque;
pub const HWND = ?*anyopaque;
pub const HDC = ?*anyopaque;
pub const HBITMAP = ?*anyopaque;
pub const HGDIOBJ = ?*anyopaque;
pub const HFONT = ?*anyopaque;
pub const HINSTANCE = ?*anyopaque;

pub const BOOL = i32;
pub const UINT = u32;
pub const DWORD = u32;
pub const WPARAM = usize;
pub const LPARAM = isize;
pub const LRESULT = isize;

pub const POINT = extern struct { x: i32, y: i32 };

pub const RECT = extern struct {
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
    pub fn w(self: RECT) i32 { return self.right - self.left; }
    pub fn h(self: RECT) i32 { return self.bottom - self.top; }
};

pub const MSG = extern struct {
    hwnd: HWND,
    message: UINT,
    wParam: WPARAM,
    lParam: LPARAM,
    time: DWORD,
    pt: POINT,
    lPrivate: DWORD,
};

pub const WNDPROC = *const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) LRESULT;

pub const WNDCLASSEXW = extern struct {
    cbSize: UINT,
    style: UINT,
    lpfnWndProc: ?WNDPROC,
    cbClsExtra: i32,
    cbWndExtra: i32,
    hInstance: HINSTANCE,
    hIcon: ?*anyopaque,
    hCursor: ?*anyopaque,
    hbrBackground: ?*anyopaque,
    lpszMenuName: ?[*:0]const u16,
    lpszClassName: ?[*:0]const u16,
    hIconSm: ?*anyopaque,
};

pub const RGBQUAD = extern struct {
    rgbBlue: u8,
    rgbGreen: u8,
    rgbRed: u8,
    rgbReserved: u8,
};

pub const BITMAPINFOHEADER = extern struct {
    biSize: DWORD,
    biWidth: i32,
    biHeight: i32,
    biPlanes: u16,
    biBitCount: u16,
    biCompression: DWORD,
    biSizeImage: DWORD,
    biXPelsPerMeter: i32,
    biYPelsPerMeter: i32,
    biClrUsed: DWORD,
    biClrImportant: DWORD,
};

pub const BITMAPINFO = extern struct {
    bmiHeader: BITMAPINFOHEADER,
    bmiColors: [1]RGBQUAD,
};

pub const WS = struct {
    pub const POPUP: UINT = 0x80000000;
};

pub const SRCCOPY: DWORD = 0x00CC0020;

// ---- user32 ----
pub extern "user32" fn RegisterClassExW(*const WNDCLASSEXW) callconv(.c) u16;
pub extern "user32" fn CreateWindowExW(DWORD, ?[*:0]const u16, ?[*:0]const u16, DWORD, i32, i32, i32, i32, HWND, ?*anyopaque, HINSTANCE, ?*anyopaque) callconv(.c) HWND;
pub extern "user32" fn DestroyWindow(HWND) callconv(.c) BOOL;
pub extern "user32" fn DefWindowProcW(HWND, UINT, WPARAM, LPARAM) callconv(.c) LRESULT;
pub extern "user32" fn ShowWindow(HWND, i32) callconv(.c) BOOL;
pub extern "user32" fn TranslateMessage(*const MSG) callconv(.c) BOOL;
pub extern "user32" fn DispatchMessageW(*const MSG) callconv(.c) LRESULT;
pub extern "user32" fn GetDC(HWND) callconv(.c) HDC;
pub extern "user32" fn ReleaseDC(HWND, HDC) callconv(.c) i32;
pub extern "user32" fn SetWindowPos(HWND, HWND, i32, i32, i32, i32, UINT) callconv(.c) BOOL;
pub extern "user32" fn GetSystemMetrics(i32) callconv(.c) i32;
pub extern "user32" fn MessageBoxW(HWND, ?[*:0]const u16, ?[*:0]const u16, UINT) callconv(.c) i32;
pub extern "user32" fn SetProcessDPIAware() callconv(.c) BOOL;

// ---- gdi32 ----
pub extern "gdi32" fn CreateCompatibleDC(HDC) callconv(.c) HDC;
pub extern "gdi32" fn CreateDIBSection(HDC, *const BITMAPINFO, UINT, *?*anyopaque, HANDLE, DWORD) callconv(.c) HBITMAP;
pub extern "gdi32" fn SelectObject(HDC, HGDIOBJ) callconv(.c) HGDIOBJ;
pub extern "gdi32" fn DeleteObject(HGDIOBJ) callconv(.c) BOOL;
pub extern "gdi32" fn DeleteDC(HDC) callconv(.c) BOOL;
pub extern "gdi32" fn BitBlt(HDC, i32, i32, i32, i32, HDC, i32, i32, DWORD) callconv(.c) BOOL;
pub extern "gdi32" fn SetBkMode(HDC, i32) callconv(.c) i32;
pub extern "gdi32" fn SetTextColor(HDC, DWORD) callconv(.c) DWORD;
pub extern "gdi32" fn CreateFontW(i32, i32, i32, i32, i32, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, ?[*:0]const u16) callconv(.c) HFONT;
pub extern "gdi32" fn DrawTextW(HDC, ?[*:0]const u16, i32, *RECT, UINT) callconv(.c) i32;

// ---- kernel32 ----
pub extern "kernel32" fn GetModuleHandleW(?[*:0]const u16) callconv(.c) HINSTANCE;
pub extern "kernel32" fn GetTickCount64() callconv(.c) u64;
pub extern "kernel32" fn QueryPerformanceCounter(*i64) callconv(.c) BOOL;

// Convert a UTF-8 string literal to a nul-terminated UTF-16 buffer at compile time.
pub fn wstr(comptime text: []const u8) *const [utf16Units(text):0]u16 {
    return comptime blk: {
        @setEvalBranchQuota(100000);
        var out: [utf16Units(text):0]u16 = undefined;
        var src: usize = 0;
        var dst: usize = 0;
        while (src < text.len) {
            const n = sequenceLength(text[src]);
            const cp = decodeCodepoint(text[src .. src + n]);
            if (cp <= 0xFFFF) {
                out[dst] = @intCast(cp);
                dst += 1;
            } else {
                const v = cp - 0x10000;
                out[dst] = @intCast(0xD800 + (v >> 10));
                out[dst + 1] = @intCast(0xDC00 + (v & 0x3FF));
                dst += 2;
            }
            src += n;
        }
        out[dst] = 0;
        const frozen = out;
        break :blk &frozen;
    };
}

fn utf16Units(comptime text: []const u8) usize {
    @setEvalBranchQuota(100000);
    var total: usize = 0;
    var i: usize = 0;
    while (i < text.len) {
        const n = sequenceLength(text[i]);
        total += if (decodeCodepoint(text[i .. i + n]) > 0xFFFF) 2 else 1;
        i += n;
    }
    return total;
}

fn sequenceLength(first: u8) usize {
    if (first < 0x80) return 1;
    if (first < 0xE0) return 2;
    if (first < 0xF0) return 3;
    return 4;
}

fn decodeCodepoint(bytes: []const u8) u21 {
    return switch (bytes.len) {
        1 => bytes[0],
        2 => (@as(u21, bytes[0] & 0x1F) << 6) | (bytes[1] & 0x3F),
        3 => (@as(u21, bytes[0] & 0x0F) << 12) | (@as(u21, bytes[1] & 0x3F) << 6) | (bytes[2] & 0x3F),
        4 => (@as(u21, bytes[0] & 0x07) << 18) | (@as(u21, bytes[1] & 0x3F) << 12) | (@as(u21, bytes[2] & 0x3F) << 6) | (bytes[3] & 0x3F),
        else => 0xFFFD,
    };
}

// Runtime ASCII to UTF-16 conversion for short dynamic labels.
pub fn asciiToW(buf: []u16, text: []const u8) [:0]u16 {
    const n = @min(text.len, buf.len - 1);
    for (text[0..n], 0..) |c, i| buf[i] = c;
    buf[n] = 0;
    return buf[0..n :0];
}
