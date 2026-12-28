import Foundation
import CoreGraphics
import ImageIO

// Separate access grant so replacing the graphics folder never replaces Play.
// The title screen and its loading task retain the grant until decoding ends.
final class GraphicsFolder {
    private static let key = "EPPort.graphicsFolder.v1"
    private let scoped: Bool
    let url: URL
    private init(_ selected: URL) {
        url = selected
        scoped = selected.startAccessingSecurityScopedResource()
    }
    deinit { if scoped { url.stopAccessingSecurityScopedResource() } }

    static func connect(_ url: URL) throws -> GraphicsFolder {
        let link = GraphicsFolder(url)
        guard link.hasFiles() else {
            throw Stage.Failure(message: "압축을 푼 뒤 assets와 images가 함께 보이는 HD 폴더를 선택하세요.")
        }
        try link.save()
        SessionLog.record("MAP000 HD 폴더 연결")
        return link
    }
    private func hasFiles() -> Bool {
        for path in ["assets/assets/raw/da5/FLOOR0.DAT", "assets/assets/raw/da3/CPULV1X.MFM",
                     "images/ImageResources/images/stage-maps/MAP000.png"] {
            var file = url
            for part in path.split(separator: "/") {
                file.appendPathComponent(String(part))
                guard let attrs = try? file.resourceValues(forKeys: [.isSymbolicLinkKey]),
                      attrs.isSymbolicLink != true else { return false }
            }
            guard FileManager.default.isReadableFile(atPath: file.path) else { return false }
        }
        return true
    }
    private func save() throws {
        let data = try url.bookmarkData(options: .minimalBookmark, includingResourceValuesForKeys: nil,
                                        relativeTo: nil)
        UserDefaults.standard.set(data, forKey: Self.key)
    }
    static func restore() -> GraphicsFolder? {
        guard let data = UserDefaults.standard.data(forKey: key) else { return nil }
        do {
            var stale = false
            let url = try URL(resolvingBookmarkData: data, options: [], relativeTo: nil, bookmarkDataIsStale: &stale)
            let link = GraphicsFolder(url)
            guard link.hasFiles() else { throw CocoaError(.fileReadNoSuchFile) }
            if stale { try link.save() }
            SessionLog.record("MAP000 HD 폴더 복원")
            return link
        } catch {
            SessionLog.record("HD 폴더 복원 실패", error: error)
            return nil
        }
    }
    static func forget() { UserDefaults.standard.removeObject(forKey: key) }
}

// ImageIO downsamples the large board before allocating the destination.
// Some monster parts occupy just the top-left corner of a padded canvas.
private let stageDecode: EPStagePNG = { path, sw, sh, cw, ch, w, h, dest in
    guard let path = path, let dest = dest else { return 0 }
    return autoreleasepool { () -> Int32 in
        let url = URL(fileURLWithPath: String(cString: path))
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let props = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any],
              props[kCGImagePropertyPixelWidth] as? Int == Int(sw),
              props[kCGImagePropertyPixelHeight] as? Int == Int(sh) else { return 0 }
        let image: CGImage?
        if cw > 0 {
            let rect = CGRect(x: 0, y: 0, width: Int(cw), height: Int(ch))
            image = CGImageSourceCreateImageAtIndex(src, 0, nil)?.cropping(to: rect)
        } else if sw > 2048 {
            let options: [CFString: Any] = [kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceThumbnailMaxPixelSize: Int(w), kCGImageSourceShouldCacheImmediately: true]
            image = CGImageSourceCreateThumbnailAtIndex(src, 0, options as CFDictionary)
        } else {
            image = CGImageSourceCreateImageAtIndex(src, 0, nil)
        }
        let info = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue
        guard let bitmap = image,
              let ctx = CGContext(data: dest, width: Int(w), height: Int(h), bitsPerComponent: 8,
                                  bytesPerRow: Int(w)*4, space: CGColorSpaceCreateDeviceRGB(),
                                  bitmapInfo: info) else { return 0 }
        ctx.interpolationQuality = .high
        ctx.setBlendMode(.copy)
        ctx.draw(bitmap, in: CGRect(x: 0, y: 0, width: Int(w), height: Int(h)))
        return 1
    }
}

// Own the C++ handle for the lifetime of the screen. Construction and image
// decoding finish on the loading queue before the first game tick.
final class Stage {
    let engine: UnsafeMutableRawPointer
    let background: CGImage?
    struct Failure: LocalizedError {
        let message: String
        var errorDescription: String? { message }
    }

    let hd: Bool
    var width: Int { hd ? Int(EP_HD_W) : Int(EP_STAGE_W) }
    var height: Int { hd ? Int(EP_HD_H) : Int(EP_STAGE_H) }

    init(play: URL, graphics: GraphicsFolder?) throws {
        var error = [CChar](repeating: 0, count: 1024)
        guard let opened = ep_stage_open(play.path, &error, 1024) else {
            throw Failure(message: String(cString: error))
        }
        if let folder = graphics {
            let ok = withExtendedLifetime(folder) {
                ep_stage_attach_hd(opened, folder.url.path, stageDecode, &error, 1024)
            }
            guard ok == 1 else {
                ep_stage_close(opened)
                throw Failure(message: String(cString: error) + " 홈에서 HD 폴더를 변경하거나 연결 해제하세요.")
            }
        }
        hd = graphics != nil
        engine = opened
        let state = ep_stage_state(opened)
        background = hd ? nil : Self.loadMap(play, width: Int(state.mapWidth), height: Int(state.mapHeight))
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
