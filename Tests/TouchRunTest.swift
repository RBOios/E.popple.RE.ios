import Foundation

@main
struct TouchRunTest {
    static func main() {
        let screens: [(CGFloat, CGFloat)] = [(320, 568), (360, 740), (375, 667), (390, 844),
                       (430, 932), (768, 1024), (744, 1133), (834, 1194), (1024, 1366)]
        for (w, h) in screens {
            for size in [CGSize(width: w, height: h), CGSize(width: h, height: w),
                         CGSize(width: h - 100, height: w - 28)] {
                let layout = PlayLayout(size: size, stage: true, canRun: true)
                let pad = layout.diamond!
                precondition(pad.target >= 44 && pad.radiusFromCenter * CGFloat(2).squareRoot() > pad.target)
                precondition(layout.sceneWidth >= 220)
                let sceneHeight: CGFloat = layout.sceneWidth / layout.ratio
                if layout.side {
                    let totalWidth: CGFloat = layout.stick + layout.sceneWidth + pad.side + CGFloat(8)
                    let totalHeight: CGFloat = max(sceneHeight, pad.side) + CGFloat(46)
                    precondition(totalWidth <= size.width)
                    precondition(totalHeight <= size.height)
                } else {
                    let totalWidth: CGFloat = layout.stick + pad.side + CGFloat(28)
                    let controlsHeight: CGFloat = max(pad.side, layout.stick)
                    let totalHeight: CGFloat = sceneHeight + controlsHeight + CGFloat(68)
                    precondition(totalWidth <= size.width)
                    precondition(totalHeight <= size.height)
                }
                precondition(PlayLayout(size: size, stage: true, canRun: false).diamond == nil)
                precondition(PlayLayout(size: size, stage: false, canRun: false).diamond == nil)
            }
        }
        print("Diamond layout passed for 27 screen sizes and safe areas")
        for dir in [-1, 1] {
            var stick = TouchRun()
            precondition(!stick.enabled && !stick.moving && !stick.requestsRun)
            stick.steer(horizontal: dir, at: 1.000)
            stick.steer(horizontal: 0, at: 1.006)
            stick.steer(horizontal: dir, at: 1.310)
            precondition(stick.requestsRun)
            stick.steer(horizontal: dir, at: 2.000)
            precondition(stick.requestsRun)
            stick.steer(horizontal: 0, at: 2.050)
            precondition(!stick.requestsRun)
            stick.steer(horizontal: dir, at: 3)
            stick.steer(horizontal: dir, at: 3.32)
            stick.steer(horizontal: 0, at: 3.34)
            stick.steer(horizontal: dir, at: 3.36)
            precondition(!stick.requestsRun)
            stick.steer(horizontal: 0, at: 3.37)
            stick.steer(horizontal: -dir, at: 3.40)
            precondition(!stick.requestsRun)
            stick.cancelGesture()
            stick.steer(horizontal: -dir, at: 3.50)
            precondition(!stick.requestsRun)
            stick.toggle()
            precondition(stick.requestsRun)
            stick.cancelGesture()
            precondition(stick.enabled && !stick.requestsRun)
            stick.steer(horizontal: dir, at: 5)
            precondition(stick.requestsRun)
            stick.toggle()
            precondition(!stick.enabled && !stick.requestsRun && stick.moving)
            stick.cancelGesture()
            stick.steer(horizontal: dir, at: 10)
            stick.steer(horizontal: 0, at: 10.13)
            stick.steer(horizontal: dir, at: 10.35)
            precondition(stick.requestsRun)
        }
        print("Touch run passed for both directions, fast release, timeout, pause and toggle")
    }
}
