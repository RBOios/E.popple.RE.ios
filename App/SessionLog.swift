import Foundation

// Keep the controller IDs stable. Dispatch and logging both switch on this
// type so a new checkpoint cannot silently outgrow a separate name array.
enum StartPoint: Int, CaseIterable {
    case first = 0, solo = 1, pair = 2, next = 3, lift = 4, north = 5
    case returnPath = 6, crossing = 7, rewards = 8, island = 9
    case candy = 10, west = 11, posts = 12, east = 13, ramp = 14, disk = 15, terminal = 16, boss1 = 17, rain = 18, belts = 19, rainGate = 20, rainDisk = 21, rainLower = 22, rainEast = 23, summit = 24, cliff = 25, switches = 26, cave = 27, heights = 28, encounter = 29, tunnel = 30, machine = 31

    var isStage: Bool { self != .solo && self != .pair }

    func logEntry(farBank: Bool) -> String {
        switch self {
        case .first: return "MAP000 시작"
        case .solo: return "1인 연습 시작"
        case .pair: return "2인 연습 시작"
        case .next: return "MAP001 바로 시작"
        case .lift: return "MAP001 리프트 위에서 시작"
        case .north: return "MAP001 북쪽 전투 시작"
        case .returnPath: return "MAP001 열쇠 획득 후 시작"
        case .crossing: return farBank ? "MAP002 두 번째 발판 시작" : "MAP002 첫 전투 시작"
        case .rewards: return "MAP002 아이템부터 시작"
        case .island: return "MAP002 디스크 전투 후 시작"
        case .candy: return "MAP002 사탕부터 시작"
        case .west: return farBank ? "MAP002 무너지는 다리부터 시작" : "MAP002 서쪽 길부터 시작"
        case .machine: return farBank ? "MAPBOSS3 기계실 전투 재도전" : "MAPBOSS3 기계실에서 시작"
        case .tunnel: return farBank ? "MAPBOSS3 세 번째 바위에서 재도전" : "MAPBOSS3 동굴 통로에서 시작"
        case .encounter: return farBank ? "MAP004 동굴 앞 전투 재도전" : "MAP004 검을 든 상대와의 대화 전 시작"
        case .heights: return farBank ? "MAP004 위층에서 재도전" : "MAP004 바위 광장 전투 후 시작"
        case .cave: return farBank ? "MAP004 공중전화에서 재도전" : "MAP004 스위치 작동 후 시작"
        case .switches: return farBank ? "MAP004 스위치 방 재도전" : "MAP004 은색 발판 구간에서 시작"
        case .cliff: return "MAP004 바위 지대에서 시작"
        case .summit: return "MAP003 동쪽 계단에서 시작"
        case .rainEast: return "MAP003 두 번째 디스크 열쇠 획득 후 시작"
        case .rainLower: return "MAP003 첫 디스크 열쇠 획득 후 시작"
        case .rainDisk: return "MAP003 위층 출입문에서 시작"
        case .rainGate: return "MAP003 위층 계단에서 시작"
        case .belts: return "MAP003 보라색 컨베이어에서 시작"
        case .rain: return "MAP003 입구에서 시작"
        case .boss1: return "MAPBOSS1 하드디스크 보스전 시작"
        case .terminal: return farBank ? "MAP002 서쪽 단말기 작동 후 시작" : "MAP002 두 번째 디스크 열쇠 획득 후 시작"
        case .disk: return farBank ? "MAP002 중앙 리프트부터 시작" : "MAP002 디스크 열쇠 획득 후 시작"
        case .ramp: return "MAP002 컨베이어부터 시작"
        case .east: return "MAP002 동쪽 길부터 시작"
        case .posts: return "MAP002 윗길부터 시작"
        }
    }
}

// The same list drives touch and gamepad navigation. Section identifiers
// never enter the stage dispatcher, and retry keeps its own start point.
struct TitleMenu {
    enum Section: String, Hashable {
        case home = "홈", stages = "구간 선택", training = "연습 모드"
        case one = "MAP001", early = "MAP002 · 전반", late = "MAP002 · 후반", three = "MAP003", threeEast = "MAP003 · 열쇠와 동쪽 길", four = "MAP004"
        case machines = "MAPBOSS3 · 동굴과 기계실"

        var parent: Section {
            switch self {
            case .threeEast, .four, .machines: return .three
            case .one, .early, .late, .three: return .stages
            default: return .home
            }
        }

        var points: [StartPoint] {
            switch self {
            case .one: return [.next, .lift, .north, .returnPath]
            case .early: return [.crossing, .rewards, .island, .west, .posts]
            case .late: return [.candy, .east, .ramp, .disk, .terminal]
            case .three: return [.rain, .belts]
            case .machines: return [.tunnel, .machine]
            case .four: return [.cliff, .switches, .cave, .heights, .encounter]
            case .threeEast: return [.rainGate, .rainDisk, .rainLower, .rainEast, .summit]
            case .training: return [.solo, .pair]
            default: return []
            }
        }
    }

    enum Item: Hashable {
        case play(StartPoint)
        case open(Section)
    }

    let available: Set<StartPoint>
    private(set) var section = Section.home
    private(set) var focus = Item.play(.first)

    init(_ points: Set<StartPoint> = []) {
        available = points.union([.first, .solo, .pair])
    }

    var items: [Item] {
        switch section {
        case .home:
            var rows: [Item] = [.play(.first)]
            if let latest = StartPoint.allCases.last(where: { $0.isStage && available.contains($0) }),
               latest != .first {
                rows += [.play(latest), .open(.stages)]
            }
            rows.append(.open(.training))
            return rows
        case .stages:
            let groups: [Section] = [.one, .early, .late]
            var rows = groups.filter { !available.isDisjoint(with: $0.points) }.map(Item.open)
            if available.contains(.boss1) { rows.append(.play(.boss1)) }
            if available.contains(.switches) || available.contains(.cliff) || available.contains(.belts) || available.contains(.rainGate) ||
                !available.isDisjoint(with: Section.threeEast.points) { rows.append(.open(.three)) }
            else if available.contains(.rain) { rows.append(.play(.rain)) }
            return rows
        case .three:
            var rows = section.points.filter { available.contains($0) }.map(Item.play)
            let east = Section.threeEast.points.filter { available.contains($0) }
            if rows.count + east.count + (available.contains(.cliff) || available.contains(.switches) ? 1 : 0) > 5 { rows.append(.open(.threeEast)) }
            else { rows += east.map(Item.play) }
            if available.contains(.switches) { rows.append(.open(.four)) }
            else if available.contains(.cliff) { rows.append(.play(.cliff)) }
            if available.contains(.machine) { rows.append(.open(.machines)) }
            else if available.contains(.tunnel) { rows.append(.play(.tunnel)) }
            return rows
        default:
            return section.points.filter { available.contains($0) }.map(Item.play)
        }
    }

    mutating func move(up: Bool) {
        let rows = items
        guard let i = rows.firstIndex(of: focus) else { return }
        focus = rows[(i + (up ? rows.count - 1 : 1)) % rows.count]
    }

    mutating func select(_ item: Item) -> StartPoint? {
        guard items.contains(item) else { return nil }
        switch item {
        case .play(let point):
            focus = item
            return point
        case .open(let target):
            section = target
            focus = items.first ?? .play(.first)
            return nil
        }
    }

    mutating func back() -> Bool {
        guard section != .home else { return false }
        focus = .open(section)
        section = section.parent
        return true
    }
}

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
