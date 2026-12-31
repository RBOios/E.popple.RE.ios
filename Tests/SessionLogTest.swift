import Foundation

@main
struct SessionLogTest {
    static func main() throws {
        // The former entries[index] lookup crashed on menu IDs 10 and 11.
        for id in 0...18 {
            guard let point = StartPoint(rawValue: id) else { fatalError("Missing start point") }
            precondition(point.isStage == (id != 1 && id != 2))
            for far in [false, true] {
                precondition(!point.logEntry(farBank: far).isEmpty)
            }
        }
        precondition(StartPoint(rawValue: 10)?.logEntry(farBank: false) == "MAP002 사탕부터 시작")
        precondition(StartPoint(rawValue: 11)?.logEntry(farBank: false) == "MAP002 서쪽 길부터 시작")
        precondition(StartPoint(rawValue: 11)?.logEntry(farBank: true) == "MAP002 무너지는 다리부터 시작")
        precondition(StartPoint(rawValue: 12)?.logEntry(farBank: false) == "MAP002 윗길부터 시작")
        precondition(StartPoint(rawValue: 13)?.logEntry(farBank: false) == "MAP002 동쪽 길부터 시작")
        precondition(StartPoint(rawValue: 14)?.logEntry(farBank: false) == "MAP002 컨베이어부터 시작")
        precondition(StartPoint(rawValue: 15)?.logEntry(farBank: false) == "MAP002 디스크 열쇠 획득 후 시작")
        precondition(StartPoint(rawValue: 15)?.logEntry(farBank: true) == "MAP002 중앙 리프트부터 시작")
        precondition(StartPoint(rawValue: 16)?.logEntry(farBank: false) == "MAP002 두 번째 디스크 열쇠 획득 후 시작")
        precondition(StartPoint(rawValue: 16)?.logEntry(farBank: true) == "MAP002 서쪽 단말기 작동 후 시작")
        precondition(StartPoint(rawValue: 17)?.logEntry(farBank: false) == "MAPBOSS1 하드디스크 보스전 시작")
        precondition(StartPoint(rawValue: 18)?.logEntry(farBank: false) == "MAP003 입구에서 시작")
        precondition(StartPoint(rawValue: 19) == nil)
        precondition(StartPoint(rawValue: -1) == nil && StartPoint(rawValue: Int.max) == nil)
        print("Start point IDs and retry labels passed")
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        try fm.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: root) }
        let other = root.appendingPathComponent("keep.txt")
        let original = Data("unrelated document".utf8)
        try original.write(to: other)

        do {
            let first = try SessionLog(directory: root)
            first.write("백그라운드 진입")
            first.write("앱 활성화")
            let error = NSError(domain: NSCocoaErrorDomain, code: 260,
                                userInfo: [NSLocalizedDescriptionKey: "private/folder"])
            first.write("폴더 오류", error: error)
            DispatchQueue.concurrentPerform(iterations: 64) { n in first.write("event-\(n)") }
            let contents = try String(contentsOf: first.url, encoding: .utf8)
            let lines = contents.split(separator: "\n")
            precondition(lines.count == 68 && lines[0].contains("앱 시작"))
            precondition(lines[1].contains("백그라운드") && lines[2].contains("앱 활성화"))
            precondition(lines[3].contains("260") && !contents.contains("private/folder"))
            let events = lines.dropFirst(4).compactMap { $0.split(separator: " ").last.map(String.init) }
            precondition(Set(events) == Set((0..<64).map { "event-\($0)" }))
        }

        let next = try SessionLog(directory: root)
        let fresh = try String(contentsOf: next.url, encoding: .utf8)
        precondition(fresh.contains("앱 시작") && fresh.split(separator: "\n").count == 1)
        precondition(!fresh.contains("event-") && !fresh.contains("백그라운드"))
        next.write("새 실행")
        let updated = try String(contentsOf: next.url, encoding: .utf8)
        precondition(updated.hasPrefix(fresh) && updated.hasSuffix("새 실행\n"))
        let files = try fm.contentsOfDirectory(atPath: root.path)
        let preserved = try Data(contentsOf: other)
        precondition(files.sorted() == ["EPPort.log", "keep.txt"] && preserved == original)
        let unavailable = try? SessionLog(directory: other)
        precondition(unavailable == nil)
        print("Session log passed: append, concurrent writes, redaction, relaunch, unrelated files, write failure")
    }
}
