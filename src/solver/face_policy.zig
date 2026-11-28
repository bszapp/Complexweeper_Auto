// Cosmetic animation is not a game state that blocks automation.
const FaceState = @import("../vision/sprites.zig").FaceState;
pub const State = enum { active, lost, win };
pub fn classify(face: FaceState) State {
    return switch (face) {
        .normal, .down, .scan => .active,
        .dead => .lost,
        .win => .win,
    };
}
// A stalled input can signal loss/win before the expected tile appears.
// Never add a sleep: only bound the frequency of independent face captures.
pub fn stalledProbeDue(now: u64, pending_at: u64, last_face_at: u64) bool {
    return now -| pending_at >= 100 and now -| last_face_at >= 100;
}
