/// Recognize contacts on the input event timeline, even when the first
/// press AND release happen between two 60 Hz game updates.
struct TouchRun {
    private var previous = 0
    private var firstDirection = 0
    private var firstTime = 0.0
    private var repeated = false
    private(set) var enabled = false

    var moving: Bool { previous != 0 }
    var requestsRun: Bool { moving && (enabled || repeated) }

    mutating func steer(horizontal: Int, at seconds: Double) {
        guard horizontal != previous else { return }
        let released = previous == 0
        previous = horizontal
        repeated = false
        guard moving else { return }
        if released && horizontal == firstDirection && seconds >= firstTime && seconds <= firstTime + 0.35 {
            repeated = true
            firstDirection = 0
        } else {
            firstTime = seconds
            firstDirection = horizontal
        }
    }

    mutating func toggle() {
        enabled.toggle()
        firstDirection = 0
        repeated = false
    }

    mutating func cancelGesture() {
        previous = 0
        firstDirection = 0
        repeated = false
    }
}
