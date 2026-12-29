import Foundation

/// A contact starts on the left button. Sliding directly to A transfers
/// that contact to one jump, without leaving a run request after landing.
struct TouchRun {
    private enum Phase { case idle, held, finished }
    private var phase = Phase.idle
    var held: Bool { phase == .held }

    mutating func drag(_ location: CGPoint, in pad: ActionDiamond) -> Bool {
        guard phase != .finished else { return false }
        let radius = pad.target / 2
        let x = location.x - radius
        let y = location.y - radius
        let offset = pad.radiusFromCenter
        if x*x + y*y <= radius*radius {
            phase = .held
            return false
        }
        guard held else { return false }
        let dx = x - offset, dy = y - offset
        if dx*dx + dy*dy <= radius*radius {
            phase = .finished
            return true
        }
        // Bridge only the narrow gap toward A. Leaving in any other
        // direction cancels the hold, including a drag toward X or B.
        if x < 0 || y < 0 || x+y > 2*offset || abs(x-y) > radius {
            phase = .finished
        }
        return false
    }

    mutating func cancelGesture() { phase = .idle }
}
