import Foundation

/// The four targets are circles. Nearest neighbours are separated by a
/// diagonal of length sqrt(2) * radiusFromCenter, including the touch halo.
struct ActionDiamond {
    let diameter: CGFloat
    let radiusFromCenter: CGFloat
    var target: CGFloat { diameter + 4 }
    var side: CGFloat { radiusFromCenter * 2 + target }

    init(stick: CGFloat, available: CGFloat) {
        // Retain the previous three-button diameter when space permits.
        // On narrow screens reserve at least 44 pt for each touch target.
        let preferred: CGFloat = min(84, max(46, stick * 0.46))
        diameter = max(40, min(preferred, floor((available - 4) / 2.68)))
        radiusFromCenter = diameter * 0.84
    }
}

/// Keep room for the movement stick and an unobstructed 4:3 stage.
struct PlayLayout {
    let side: Bool
    let stick: CGFloat
    let diamond: ActionDiamond?
    let ratio: CGFloat
    let sceneWidth: CGFloat

    init(size: CGSize, stage: Bool, canRun: Bool) {
        let horizontal = (size.width > 520 && size.height < 470) || (stage && size.width > 420 && size.width > size.height * 1.2)
        side = horizontal
        let ideal: CGFloat = horizontal ? size.width * (stage ? 0.146 : 0.175) : min(size.width * 0.4, size.height * 0.22)
        let pad: CGFloat = max(90, min(174, ideal))
        stick = pad
        let available: CGFloat = horizontal ? min(size.height - 56, size.width - pad - 284) : size.width - pad - 36
        let cluster = canRun ? ActionDiamond(stick: pad, available: available) : nil
        diamond = cluster
        let actions: CGFloat = cluster?.side ?? pad
        ratio = stage ? 4.0/3.0 : 16.0/9.0
        let width: CGFloat = size.width - (horizontal ? pad + actions + 12 : 0)
        let height: CGFloat = size.height - (horizontal ? 54 : max(actions, pad) + 104)
        sceneWidth = min(width, max(60, height) * ratio)
    }
}
