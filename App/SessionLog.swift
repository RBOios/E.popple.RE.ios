import Foundation

/// One writer per app process. Scene changes and view creation never reset the file.
final class SessionLog {
    static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "?"
    static let shared: SessionLog? = {
        guard let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first else {
            return nil
        }
        return try? SessionLog(directory: documents)
    }()

    let url: URL
    private let output: FileHandle
    private let lock = NSLock()
    private let clock: ISO8601DateFormatter

    init(directory: URL) throws {
        let clock = ISO8601DateFormatter()
        clock.timeZone = .current
        clock.formatOptions = [.withInternetDateTime, .withFractionalSeconds]
        self.clock = clock
        let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "?"
        let system = ProcessInfo.processInfo.operatingSystemVersionString
        let header = "\(clock.string(from: Date())) 앱 시작 · EP Port \(Self.version) (\(build)) · \(system)\n"

        // Replace even a longer previous log without disturbing any other document.
        var file = directory.appendingPathComponent("EPPort.log")
        try Data(header.utf8).write(to: file, options: .atomic)
        var flags = URLResourceValues()
        flags.isExcludedFromBackup = true
        try? file.setResourceValues(flags)
        url = file
        output = try FileHandle(forWritingTo: file)
        try output.seekToEnd()
    }

    // Pass only app-defined messages. File provider errors can include private paths.
    func write(_ event: String, error: Error? = nil) {
        lock.lock()
        defer { lock.unlock() }
        let code = error.map { " [\(($0 as NSError).domain) \(($0 as NSError).code)]" } ?? ""
        let line = "\(clock.string(from: Date())) \(event)\(code)\n"
        // Write each event directly so it is readable even after a forced quit.
        try? output.write(contentsOf: Data(line.utf8))
    }

    static func record(_ event: String, error: Error? = nil) {
        shared?.write(event, error: error)
    }
}
