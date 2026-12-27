import Foundation
import CoreGraphics
import ImageIO

// Own the C++ handle for the lifetime of the screen. Construction and image
// decoding finish on the loading queue before the first game tick.
final class Stage {
    let engine: UnsafeMutableRawPointer
    let background: CGImage?
    struct Failure: LocalizedError {
        let message: String
        var errorDescription: String? { message }
    }

    init(play: URL) throws {
        var error = [CChar](repeating: 0, count: 1024)
        guard let opened = ep_stage_open(play.path, &error, 1024) else {
            throw Failure(message: String(cString: error))
        }
        engine = opened
        let state = ep_stage_state(opened)
        background = Self.loadMap(play, width: Int(state.mapWidth), height: Int(state.mapHeight))
    }

    deinit { ep_stage_close(engine) }

    // Accept a standalone map only when it covers the full level at a uniform
    // integer scale. Bound the decoded backing store even for a large PNG.
    private static func loadMap(_ play: URL, width: Int, height: Int) -> CGImage? {
        let names = ["Remaster/images/stage-maps/MAP000.png",
                     "Remaster/assets/images/stage-maps/MAP000.png",
                     "Remaster/assets/stage-maps/MAP000.png",
                     "stage-maps/MAP000.png"]
        for name in names {
            var url = play
            var safe = true
            for component in name.split(separator: "/") {
                url.appendPathComponent(String(component))
                guard let facts = try? url.resourceValues(forKeys: [.isSymbolicLinkKey]),
                      facts.isSymbolicLink != true else { safe = false; break }
            }
            guard safe, let size = try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize,
                  size > 0, size <= 268435456,
                  let src = CGImageSourceCreateWithURL(url as CFURL, nil),
                  let props = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any],
                  let w = props[kCGImagePropertyPixelWidth] as? Int,
                  let h = props[kCGImagePropertyPixelHeight] as? Int,
                  w >= width, w <= 24576, h <= 12288, w % width == 0,
                  h == height * (w / width) else { continue }
            let options: [CFString: Any] = [kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceThumbnailMaxPixelSize: min(w, 6400),
                kCGImageSourceShouldCacheImmediately: true]
            if let image = CGImageSourceCreateThumbnailAtIndex(src, 0, options as CFDictionary) { return image }
        }
        return nil
    }
}
