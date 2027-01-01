import Foundation
import SwiftUI
import UIKit

enum Edition: String, CaseIterable, Identifiable {
    case pc = "pcfiles", films = "films", legacy = "epfiles"
    var id: String { rawValue }
    var label: String {
        switch self {
        case .pc: return "PC판"
        case .films: return "영상만"
        case .legacy: return "APK 기준판"
        }
    }
    var name: String {
        switch self {
        case .pc: return "PoppleHD 1.0 / 1.1"
        case .films: return "EP-Films.zip"
        case .legacy: return "EPv1.0.2612211015.zip"
        }
    }
    var count: Int { self == .pc ? 259 : (self == .films ? 5 : 260) }
    var space: String { self == .films ? "101.9 MB" : "4.44 GB" }
    var instructions: String {
        switch self {
        case .pc: return "PC판 1.0 또는 1.1의 Play 폴더나 그 상위 폴더를 선택하세요. 소스 자료는 Popple-iOS-Port 폴더를 선택하세요."
        case .films: return "영상 3개와 음악 2개가 든 Play 폴더 또는 그 상위 폴더를 선택하세요."
        case .legacy: return "압축을 푼 EPv1.0.2612211015 폴더 또는 그 안의 Play 폴더를 선택하세요."
        }
    }
}

private final class Work {
    private let lock = NSLock()
    private var stop = false
    let report: (String, Double) -> Void
    init(_ report: @escaping (String, Double) -> Void) { self.report = report }
    func cancel() { lock.lock(); stop = true; lock.unlock() }
    var cancelled: Bool { lock.lock(); defer { lock.unlock() }; return stop }
}

private let callback: EPProgress = { opaque, path, count, total in
    guard let opaque = opaque, let path = path, total > 0 else { return 1 }
    let work = Unmanaged<Work>.fromOpaque(opaque).takeUnretainedValue()
    if work.cancelled { return 1 }
    work.report(String(cString: path), Double(count) / Double(total))
    return 0
}

private struct Problem: LocalizedError {
    let reason: String
    var errorDescription: String? { reason }
}

private enum DataStore {
    static var home: URL {
        FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("EPPort", isDirectory: true)
    }
    static var installed: URL { home.appendingPathComponent("EP1221", isDirectory: true) }
    static var staging: URL { home.appendingPathComponent("Importing", isDirectory: true) }

    static func prepare() throws {
        let fm = FileManager.default
        var folder = home
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try folder.setResourceValues(values)
        if fm.fileExists(atPath: staging.path) { try fm.removeItem(at: staging) }
    }

    static var edition: Edition {
        let marker = installed.appendingPathComponent(".edition")
        if let name = try? String(contentsOf: marker, encoding: .utf8), let value = Edition(rawValue: name) {
            return value
        }
        if FileManager.default.fileExists(atPath: installed.path) { return .legacy }
        return .pc
    }

    static func perform(zip: URL?, edition: Edition, work: Work) throws {
        guard let manifest = Bundle.main.path(forResource: edition.rawValue, ofType: "tsv") else {
            throw Problem(reason: "앱에 설치 목록이 없습니다.")
        }
        let fm = FileManager.default
        try prepare()
        let handle = Unmanaged.passUnretained(work).toOpaque()
        var error = [CChar](repeating: 0, count: 2048)
        func run(_ source: URL?) throws {
            let rc: Int32
            if let source = source {
                rc = ep_process(manifest, source.path, staging.path, callback, handle, &error, 2048)
            } else {
                rc = ep_process(manifest, nil, installed.path, callback, handle, &error, 2048)
            }
            if rc == 2 || work.cancelled { throw CancellationError() }
            if rc != 0 { throw Problem(reason: String(cString: error)) }
        }
        if let zip = zip {
            let access = zip.startAccessingSecurityScopedResource()
            defer {
                if access { zip.stopAccessingSecurityScopedResource() }
                if fm.fileExists(atPath: staging.path) { try? fm.removeItem(at: staging) }
            }
            var fileError: NSError?
            var result: Result<Void, Error>?
            NSFileCoordinator().coordinate(readingItemAt: zip, options: .withoutChanges, error: &fileError) { url in
                result = Result {
                    let isFolder = try url.resourceValues(forKeys: [.isDirectoryKey]).isDirectory == true
                    if isFolder {
                        let files = try fm.contentsOfDirectory(at: url, includingPropertiesForKeys: nil, options: .skipsHiddenFiles)
                        let supported = ["popplehd-v1.0.zip", "popplehd-v1.1.261231.zip"]
                        let matches = files.filter { supported.contains($0.lastPathComponent.lowercased()) }
                        guard matches.count == 1, let source = matches.first else {
                            throw Problem(reason: "PC판 한 버전의 .zip과 분할 파일이 함께 있는 폴더를 선택하세요. 1.0은 .z08까지, 1.1은 .z09까지 필요합니다.")
                        }
                        try run(source)
                    } else {
                        try run(url)
                    }
                }
            }
            if let fileError = fileError { throw fileError }
            guard let result = result else { throw Problem(reason: "ZIP 파일을 열 수 없습니다.") }
            try result.get()
            if work.cancelled { throw CancellationError() }
            try edition.rawValue.write(to: staging.appendingPathComponent(".edition"), atomically: true, encoding: .utf8)
            try fm.moveItem(at: staging, to: installed)
        } else {
            try run(nil)
        }
    }
}

// Retain the original picker URL for the lifetime of all child readers.
// A link is never passed to the ZIP importer or to a file deletion routine.
private final class FolderLink {
    private struct Record: Codable {
        let bookmark: Data
        let edition: String
    }
    private static let key = "EPPort.selectedFolder.v1"
    static var saved: Bool { UserDefaults.standard.data(forKey: key) != nil }
    static func forget() { UserDefaults.standard.removeObject(forKey: key) }

    let selected: URL
    let edition: Edition
    private let scoped: Bool
    private(set) var sourceGraphics: GraphicsFolder?
    private(set) var play: URL
    private(set) var persistent = true

    private init(_ selected: URL, edition: Edition) {
        self.selected = selected
        self.edition = edition
        play = selected
        scoped = selected.startAccessingSecurityScopedResource()
    }
    deinit { if scoped { selected.stopAccessingSecurityScopedResource() } }

    private func save() {
        do {
            let bookmark = try selected.bookmarkData(options: .minimalBookmark,
                                                      includingResourceValuesForKeys: nil, relativeTo: nil)
            let bytes = try PropertyListEncoder().encode(Record(bookmark: bookmark, edition: edition.rawValue))
            UserDefaults.standard.set(bytes, forKey: Self.key)
            persistent = true
        } catch {
            SessionLog.record("폴더 접근 권한 저장 실패", error: error)
            Self.forget()
            persistent = false
        }
    }

    static func restore(work: Work) throws -> FolderLink {
        guard let bytes = UserDefaults.standard.data(forKey: key) else { throw CocoaError(.fileNoSuchFile) }
        let record = try PropertyListDecoder().decode(Record.self, from: bytes)
        guard let edition = Edition(rawValue: record.edition) else { throw CocoaError(.fileReadCorruptFile) }
        var stale = false
        let url = try URL(resolvingBookmarkData: record.bookmark, options: [], relativeTo: nil,
                          bookmarkDataIsStale: &stale)
        let link = FolderLink(url, edition: edition)
        try link.check(work: work, sizesOnly: true)
        if stale { link.save() }
        return link
    }

    static func connect(_ url: URL, edition: Edition, work: Work) throws -> FolderLink {
        let link = FolderLink(url, edition: edition)
        try link.check(work: work, sizesOnly: false)
        link.save()
        return link
    }

    // Only inspect known relative paths under the picker's permission.
    private func locate(_ root: URL) throws -> String {
        let wrapper: String
        switch edition {
        case .pc: wrapper = "PoppleHD-V1.0"
        case .legacy: wrapper = "EPv1.0.2612211015"
        case .films: wrapper = "EP-Films"
        }
        let fm = FileManager.default
        var matches = [String]()
        var candidates = ["", "Play", wrapper + "/Play"]
        if edition == .pc { candidates.append("PoppleHD-V1.1.261231/Play") }
        for path in candidates {
            var folder = root
            var valid = true
            for part in path.split(separator: "/") {
                folder.appendPathComponent(String(part), isDirectory: true)
                guard let attrs = try? folder.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey]),
                      attrs.isDirectory == true, attrs.isSymbolicLink != true else {
                    valid = false
                    break
                }
            }
            if valid && fm.fileExists(atPath: folder.appendingPathComponent("Byte.pop").path) {
                matches.append(path)
            }
        }
        guard matches.count == 1, let relative = matches.first else {
            throw Problem(reason: "Byte.pop과 Scene.pop이 들어 있는 Play 폴더를 직접 선택하세요. 파일을 먼저 기기에 내려받아 주세요.")
        }
        return relative
    }

    private func check(work: Work, sizesOnly: Bool) throws {
        guard let manifest = Bundle.main.path(forResource: edition.rawValue, ofType: "tsv") else {
            throw Problem(reason: "앱에 설치 목록이 없습니다.")
        }
        var coordinationError: NSError?
        var result: Result<String, Error>?
        NSFileCoordinator().coordinate(readingItemAt: selected, options: .withoutChanges, error: &coordinationError) { root in
            result = Result {
                let relative = try self.locate(root)
                let folder = relative.isEmpty ? root : root.appendingPathComponent(relative, isDirectory: true)
                var message = [CChar](repeating: 0, count: 2048)
                let context = Unmanaged.passUnretained(work).toOpaque()
                let code: Int32
                if self.edition == .pc && relative == "Play" && ep_stage_has_hd(root.path) == 1 &&
                    FileManager.default.fileExists(atPath: root.appendingPathComponent("ImageResources").path) {
                    code = ep_check_source_play(manifest, folder.path, sizesOnly ? 1 : 0, callback,
                                                context, &message, 2048)
                    if code == 0 { self.sourceGraphics = GraphicsFolder(self.selected) }
                } else {
                    code = ep_check_play(manifest, folder.path, sizesOnly ? 1 : 0, callback,
                                         context, &message, 2048)
                }
                if code == 2 || work.cancelled { throw CancellationError() }
                guard code == 0 else {
                    throw Problem(reason: String(cString: message) + "\n판본과 기기 다운로드 상태를 확인하세요.")
                }
                return relative
            }
        }
        if let error = coordinationError { throw error }
        guard let result = result else { throw Problem(reason: "폴더에 접근할 수 없습니다.") }
        let relative = try result.get()
        if work.cancelled { throw CancellationError() }
        play = relative.isEmpty ? selected : selected.appendingPathComponent(relative, isDirectory: true)
    }
}

final class Installation: ObservableObject {
    @Published private(set) var graphics = GraphicsFolder.restore()
    @Published private(set) var checkingGraphics = false
    func connectGraphics(_ url: URL, pak: Bool) {
        guard !busy else { return }
        busy = true
        checkingGraphics = true
        message = ""
        // Verify the new selection away from the UI. The old bookmark and
        // live access grant remain in place until the new one succeeds.
        queue.async {
            let result = Result { try GraphicsFolder.connect(url, pak: pak) }
            DispatchQueue.main.async {
                self.busy = false
                self.checkingGraphics = false
                switch result {
                case .success(let link):
                    self.graphics = link
                    self.failed = false
                    self.message = pak ? "HD PAK를 연결했습니다. 파일을 옮기거나 삭제하지 마세요." : "HD 폴더를 연결했습니다."
                case .failure(let error):
                    self.showError(error, operation: "HD 자료 연결")
                }
            }
        }
    }
    func unlinkGraphics() {
        GraphicsFolder.forget()
        graphics = nil
        failed = false
        message = "HD 연결을 해제했습니다. 파일은 그대로 남아 있습니다."
        SessionLog.record("HD 연결 해제")
    }
    @Published private var link: FolderLink?
    @Published private(set) var hasCopy = FileManager.default.fileExists(atPath: DataStore.installed.path)
    @Published var edition = DataStore.edition
    @Published var busy = false
    @Published var progress = 0.0
    @Published var item = ""
    @Published var message = ""
    @Published var failed = false
    @Published var cancelling = false
    private var active: Work?
    private let queue = DispatchQueue(label: "ep.files", qos: .userInitiated)
    var bundledGraphics: GraphicsFolder? { link?.sourceGraphics }
    var linked: Bool { link != nil }
    var folderName: String { link?.selected.lastPathComponent ?? "" }
    var present: Bool { linked || hasCopy }
    var copyEdition: Edition { DataStore.edition }
    var play: URL { link?.play ?? DataStore.installed.appendingPathComponent("Play", isDirectory: true) }

    init() {
        SessionLog.record(hasCopy ? "내부 복사본 확인 · \(edition.label)" : "내부 복사본 없음")
        queue.async {
            do { try DataStore.prepare() }
            catch { SessionLog.record("내부 저장소 준비 실패", error: error) }
        }
        if FolderLink.saved { perform(.restore) }
    }

    func showError(_ error: Error, operation: String = "파일 선택") {
        if let problem = error as? Problem {
            // The importer puts the affected path after a bullet. Keep just the reason.
            let reason = problem.reason.prefix { $0 != "•" && !$0.isNewline && $0 != "/" }
            SessionLog.record("\(operation) 실패 · \(reason)")
        } else {
            SessionLog.record("\(operation) 실패", error: error)
        }
        message = error.localizedDescription
        failed = true
    }

    func cancel() {
        cancelling = true
        active?.cancel()
    }

    func start(_ zip: URL?) {
        if let zip = zip {
            guard !present else { return }
            perform(.archive(zip))
        } else if let link = link {
            perform(.folder(link.selected))
        } else if hasCopy { perform(.verify) }
    }

    func connect(_ folder: URL) { perform(.folder(folder)) }

    private enum Job {
        case archive(URL), verify, folder(URL), restore
    }

    private func perform(_ job: Job) {
        guard !busy else { return }
        busy = true
        failed = false
        message = ""
        progress = 0
        switch job {
        case .archive: item = "ZIP 열기"
        case .verify: item = "파일 검사 준비 중"
        case .folder: item = "데이터 폴더 확인 중"
        case .restore: item = "폴더 다시 연결 중"
        }
        let operation = item
        SessionLog.record(operation)
        UIApplication.shared.isIdleTimerDisabled = true
        let work = Work { [weak self] file, fraction in
            DispatchQueue.main.async {
                self?.item = (file as NSString).lastPathComponent
                self?.progress = fraction
            }
        }
        active = work
        let target = edition
        queue.async {
            let result = Result<FolderLink?, Error> {
                switch job {
                case .archive(let zip): try DataStore.perform(zip: zip, edition: target, work: work)
                case .verify: try DataStore.perform(zip: nil, edition: target, work: work)
                case .folder(let url): return try FolderLink.connect(url, edition: target, work: work)
                case .restore: return try FolderLink.restore(work: work)
                }
                return nil
            }
            DispatchQueue.main.async {
                self.active = nil
                self.cancelling = false
                self.busy = false
                self.hasCopy = FileManager.default.fileExists(atPath: DataStore.installed.path)
                UIApplication.shared.isIdleTimerDisabled = false
                switch result {
                case .success(let folder):
                    if let folder = folder {
                        self.link = folder
                        self.edition = folder.edition
                        if case .restore = job {
                            self.message = "저장한 데이터 폴더에 다시 연결했습니다."
                        } else {
                            self.message = "Play 데이터의 크기와 SHA-256을 확인했습니다. 원본 폴더에서 바로 읽습니다."
                        }
                        if !folder.persistent { self.message += "\n다음 실행 시 폴더를 다시 선택해 주세요." }
                    } else {
                        self.message = "\(target.count)개 파일의 크기와 SHA-256이 모두 일치합니다."
                    }
                    if folder?.sourceGraphics != nil && self.graphics == nil {
                        self.message += "\n소스 폴더의 MAP000 HD 그래픽을 사용합니다."
                        SessionLog.record("\(operation) 성공 · PC 소스 폴더 · 기본 데이터 및 소리 142개")
                    } else {
                        SessionLog.record("\(operation) 성공 · \(self.edition.label) · \(self.edition.count)개 파일")
                    }
                case .failure(let error) where error is CancellationError:
                    SessionLog.record("\(operation) 취소")
                    self.message = "작업을 취소했습니다."
                case .failure(let error):
                    self.showError(error, operation: operation)
                    if case .restore = job {
                        self.message = "저장한 폴더를 열지 못했습니다. 데이터 폴더를 다시 선택하세요."
                        if self.hasCopy { self.message += "\n현재 앱 내부 복사본을 사용합니다." }
                    }
                }
            }
        }
    }

    func disconnect() {
        guard !busy, linked else { return }
        FolderLink.forget()
        link = nil
        SessionLog.record("폴더 연결 해제")
        if hasCopy { edition = DataStore.edition }
        failed = false
        message = hasCopy ? "폴더 연결을 해제하고 앱 내부 복사본으로 돌아왔습니다." : "연결만 해제했습니다. 원본 폴더는 그대로 남아 있습니다."
    }

    func remove() {
        guard !busy, hasCopy else { return }
        do {
            // Always use the fixed private path. Never delete the active Play URL.
            try FileManager.default.removeItem(at: DataStore.installed)
            SessionLog.record("내부 복사본 삭제")
            hasCopy = false
            failed = false
            message = "앱 내부 복사본만 지웠습니다."
        } catch { showError(error, operation: "내부 복사본 삭제") }
    }
}
