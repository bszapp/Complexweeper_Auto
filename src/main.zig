// 程序入口：窗口程序的完整主流程。
//
// main() 按 1~9 顺序走完整个生命周期：
//   1. 准备 UIAccess —— 成功时本进程拉起带令牌的新实例后退出，只有子进程继续往下走
//   2. 初始化计时器、棋盘、求解器、日志
//   3. 读环境变量开关：关闭覆盖层、棋盘内叠加、允许屏保
//   4. 抑制屏保，避免安全桌面把置顶窗口挡住
//   5. 注册窗口类，创建全屏透明覆盖层 + 右下角角标
//   6. 窗口显示前抓第一帧干净屏幕，再画首次提示
//   7. while 主循环：消息泵 → Esc/桌面变化 → step() → draw() → 上报 → 置顶 → 空闲策略
//   8. 收尾统计与资源释放
//   9. 通关后弹窗“游戏已通关”
//
// 识别、求解、模拟点击、渲染的实现都在 core/main.zig；这里只负责流程。
const std = @import("std");
const w = @import("core/win32.zig");
const core = @import("core/main.zig");
const diag = @import("common/diagnostics.zig");
const prof = @import("common/profile.zig");

// SetThreadExecutionState 的标志位：阻止系统睡眠和关屏
const ES_SYSTEM_REQUIRED: u32 = 0x00000001;
const ES_DISPLAY_REQUIRED: u32 = 0x00000002;
const ES_CONTINUOUS: u32 = 0x80000000;

pub fn main() void {
    // ===== 1. UIAccess =====
    // 必须在进程创建时确定；成功时本函数会启动带令牌的新实例后退出，
    // 只有那个子进程会继续执行下面的窗口初始化。
    const uiaccess_status = core.cw_prepare_uiaccess();
    core.have_uiaccess = uiaccess_status == 0;

    // ===== 2. 初始化引擎 =====
    _ = core.QueryPerformanceFrequency(&core.qpc_frequency);
    prof.init(core.qpc_frequency);
    core.board = .{};
    core.solver.init();
    core.session_start = prof.snap();
    core.interval_start = core.session_start;
    core.startGame();

    const startup_scope = prof.enter(.startup);
    diag.init();
    defer diag.finish();
    diag.log("startup uiaccess={any} optimize={s}", .{ core.have_uiaccess, @tagName(@import("builtin").mode) });

    // ===== 3. 环境变量开关，默认全部关闭 =====
    if (std.process.getEnvVarOwned(std.heap.page_allocator, "COMPLEXWEEPER_PROFILE_NO_OVERLAY")) |value| {
        core.no_board_overlay = std.mem.eql(u8, value, "1");
        std.heap.page_allocator.free(value);
    } else |_| {}
    // 侧边预览是安全默认值：有些显卡驱动会把分层窗口也截进屏幕
    if (std.process.getEnvVarOwned(std.heap.page_allocator, "COMPLEXWEEPER_GRID_OVERLAY")) |value| {
        core.clean_mode = !std.mem.eql(u8, value, "1");
        std.heap.page_allocator.free(value);
    } else |_| {}
    core.suppress_screensaver = true;
    if (std.process.getEnvVarOwned(std.heap.page_allocator, "COMPLEXWEEPER_ALLOW_SCREENSAVER")) |value| {
        core.suppress_screensaver = !std.mem.eql(u8, value, "1");
        std.heap.page_allocator.free(value);
    } else |_| {}

    diag.log("options no_board_overlay={any} clean_mode={any} suppress_screensaver={any} keep_top_interval_ms={d}", .{ core.no_board_overlay, core.clean_mode, core.suppress_screensaver, core.KEEP_TOP_INTERVAL_MS });

    // ===== 4. 抑制屏保 =====
    // 安全桌面以 system 完整性级别运行，UIAccess 也画不上去，
    // 所以只能靠重置空闲计时器来保持覆盖层可见。
    if (core.suppress_screensaver) {
        _ = core.SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    }

    _ = w.SetProcessDPIAware();
    core.screen = core.desktop();
    core.perf_at = w.GetTickCount64();
    diag.log("desktop {any} QPC frequency={d}", .{ core.screen, core.qpc_frequency });

    // ===== 5. 创建窗口 =====
    const inst = w.GetModuleHandleW(null);
    const cls = w.wstr("ComplexweeperAutoOverlay");
    const wc = w.WNDCLASSEXW{
        .cbSize = @sizeOf(w.WNDCLASSEXW),
        .style = 0,
        .lpfnWndProc = @ptrCast(&core.proc),
        .cbClsExtra = 0,
        .cbWndExtra = 0,
        .hInstance = inst,
        .hIcon = null,
        .hCursor = null,
        .hbrBackground = null,
        .lpszMenuName = null,
        .lpszClassName = cls,
        .hIconSm = null,
    };
    if (w.RegisterClassExW(&wc) == 0) {
        diag.log("RegisterClassExW failed error={d}", .{core.GetLastError()});
        return;
    }
    // 覆盖层铺满桌面，用来画安全格/概率提示
    core.overlay = w.CreateWindowExW(
        core.EX_LAYERED | core.EX_TRANSPARENT | core.EX_NOACTIVATE | core.EX_TOOLWINDOW | core.EX_TOPMOST,
        cls,
        cls,
        w.WS.POPUP,
        core.screen.x,
        core.screen.y,
        core.screen.w,
        core.screen.h,
        null,
        null,
        inst,
        null,
    );
    if (core.overlay == null) {
        diag.log("Create overlay failed error={d}", .{core.GetLastError()});
        return;
    }
    // 右下角角标常驻显示“自动游玩 / 正在寻找棋盘”，也是触摸退出区
    core.badge = w.CreateWindowExW(
        core.EX_LAYERED | core.EX_NOACTIVATE | core.EX_TOOLWINDOW | core.EX_TOPMOST,
        cls,
        cls,
        w.WS.POPUP,
        core.screen.x + core.screen.w - 152,
        core.screen.y + core.screen.h - 48,
        144,
        40,
        null,
        null,
        inst,
        null,
    );
    if (core.badge == null) {
        diag.log("Create badge failed error={d}", .{core.GetLastError()});
        _ = w.DestroyWindow(core.overlay);
        return;
    }
    core.enforceTopmost();
    _ = core.RegisterTouchWindow(core.badge, 0);

    // ===== 6. 第一帧 =====
    // 覆盖层显示之前先抓一张干净屏幕，避免把提示层自己拍进去。
    startup_scope.leave();
    core.step();
    core.draw();
    core.draw_dirty = false;

    // ===== 7. 主循环 =====
    // 没有 WM_TIMER 节拍，每轮主动轮询一次屏幕，做固定的 6 件事。
    var msg: w.MSG = undefined;
    while (!core.quit) {
        const loop_profile = if (diag.enabled()) prof.snap() else null;
        // ① 消息泵：处理触摸/关闭消息，WM_QUIT(0x12) 会让 quit 置位
        {
            const ps = prof.enter(.message_pump);
            defer ps.leave();
            while (core.PeekMessageW(&msg, null, 0, 0, 1) != 0) {
                if (msg.message == 0x12) {
                    core.quit = true;
                    break;
                }
                _ = w.TranslateMessage(&msg);
                _ = w.DispatchMessageW(&msg);
                if (core.quit) break;
            }
        }

        // ② Esc 或显式关闭：用户主动停止
        if (core.quit or core.GetAsyncKeyState(27) < 0) {
            core.quit = true;
            break;
        }

        // ③ 桌面尺寸/位置变化：重建截图缓冲并重新定位棋盘
        const r = blk: {
            const ps = prof.enter(.desktop_check);
            defer ps.leave();
            break :blk core.desktop();
        };
        if (!std.meta.eql(r, core.screen)) {
            core.screen = r;
            core.badge_drawn = false;
            if (core.desktop_dc != null) {
                _ = w.ReleaseDC(null, core.desktop_dc);
                core.desktop_dc = null;
            }
            core.invalidate("desktop geometry changed");
        }

        // ④⑤ 引擎一帧 + 按需重绘
        // core.step() 才是“循环游戏”的真正内容，依次做：
        //   · 找不到棋盘 → 抓全屏、模板匹配定位棋盘
        //   · 找到了 → 轮询上次点击是否生效（同时检测输赢）
        //   · 周期性重扫棋盘、读取剩余雷数计数器
        //   · 调求解器算安全格，选下一个格子并模拟鼠标点击
        // core.draw() 只把求解结果画成半透明提示，不改变游戏状态。
        const clicks_before = core.clicks;
        const pending_before = core.pending;
        const begin = core.qpc();
        core.step();
        core.perf.loop_ticks += core.qpc() - begin;
        const now = w.GetTickCount64();
        if (core.draw_dirty and now >= core.draw_at) {
            if (!core.clean_probe) core.draw() else core.drawBadge();
            core.draw_dirty = false;
            core.draw_at = now + 250;
        }

        // ⑥ 性能上报 + 定时重申置顶，防止任务管理器的“总在最前”盖上来
        core.reportPerf();
        if (now >= core.keep_top_at) {
            core.enforceTopmost();
            core.keep_top_at = now + core.KEEP_TOP_INTERVAL_MS;
        }
        if (core.quit) break;

        // ⑥ 空闲策略：找棋盘时短暂休眠；有 pending 点击时只让出 CPU，不引入轮询延迟
        if (core.geo == null and now < core.retry_at) {
            const ps = prof.enter(.retry_idle);
            defer ps.leave();
            _ = core.MsgWaitForMultipleObjectsEx(0, null, @intCast(@min(core.retry_at - now, 50)), 0x04ff, 4);
        } else if (core.clicks == clicks_before and std.meta.eql(pending_before, core.pending)) {
            const ps = prof.enter(.yield_thread);
            defer ps.leave();
            _ = core.SwitchToThread();
        }
        if (loop_profile) |before| {
            const after = prof.snap();
            if (after.elapsed(before) >= 80) {
                diag.log("slow_loop clicks_before={d} clicks_after={d} pending_before={any} pending_after={any} located={any}", .{ clicks_before, core.clicks, pending_before, core.pending, core.geo != null });
                core.reportProfile("slow_loop", before, after);
            }
        }
    }

    // ===== 8. 收尾 =====
    core.finishAction("stopped");
    if (!core.game_reported) core.reportGame(if (core.won) "win" else "stopped");
    core.reportProfile("session_final", core.session_start, prof.snap());
    diag.log("exit win={any} clicks={d} games={d}", .{ core.won, core.clicks, core.games });
    diag.flush();
    if (core.suppress_screensaver) _ = core.SetThreadExecutionState(ES_CONTINUOUS);
    {
        const ps = prof.enter(.cleanup);
        defer ps.leave();
        _ = w.DestroyWindow(core.badge);
        _ = w.DestroyWindow(core.overlay);
        if (core.desktop_dc != null) _ = w.ReleaseDC(null, core.desktop_dc);
        core.recent_clicks.deinit();
        core.capture.deinit();
        core.small_capture.deinit();
        core.face_capture.deinit();
        core.layer.deinit();
        core.badge_layer.deinit();
        core.label_surface.deinit();
    }

    // ===== 9. 通关提示 =====
    // 失败或手动退出不会弹窗，只有 won 为真才显示。
    if (core.won) _ = w.MessageBoxW(null, w.wstr("游戏已通关"), w.wstr("自动游玩"), 0x40);
}
