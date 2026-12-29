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
                checkHold(pad)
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
        print("Hold to run passed for release, cancellation, repeated taps and one jump per slide")
    }

    static func checkHold(_ pad: ActionDiamond) {
        let r = pad.target / 2
        let d = pad.radiusFromCenter
        let center = CGPoint(x: r, y: r)
        let jump = CGPoint(x: r+d, y: r+d)
        let gap = CGPoint(x: r+d/2, y: r+d/2)
        var run = TouchRun()
        precondition(!run.held)
        for _ in 0..<2 {
            precondition(!run.drag(center, in: pad) && run.held)
            run.cancelGesture()
            precondition(!run.held)
        }
        for _ in 0..<60 {
            precondition(!run.drag(center, in: pad) && run.held)
        }
        precondition(!run.drag(gap, in: pad) && run.held)
        precondition(run.drag(jump, in: pad) && !run.held)
        precondition(!run.drag(jump, in: pad) && !run.held)
        precondition(!run.drag(center, in: pad) && !run.held)
        run.cancelGesture()
        for outside in [CGPoint(x: r+2*d, y: r), CGPoint(x: r+d, y: r-d),
                        CGPoint(x: -10, y: r), CGPoint(x: r, y: r*3)] {
            precondition(!run.drag(center, in: pad) && run.held)
            precondition(!run.drag(outside, in: pad) && !run.held)
            precondition(!run.drag(jump, in: pad))
            run.cancelGesture()
        }
        precondition(!run.drag(center, in: pad))
        run.cancelGesture()
        precondition(!run.held && !run.drag(jump, in: pad))
    }
}
