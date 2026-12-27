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
        case .pc: return "PoppleHD-V1.0"
        case .films: return "EP-Films.zip"
        case .legacy: return "EPv1.0.2612211015.zip"
        }
    }
    var count: Int { self == .pc ? 259 : (self == .films ? 5 : 260) }
    var space: String { self == .films ? "101.9 MB" : "4.44 GB" }
    var instructions: String {
        switch self {
        case .pc: return ".z01부터 .z08까지와 .zip을 기기의 한 폴더에 넣고 그 폴더를 선택하세요. 압축 파일 외에 약 6GB가 필요합니다."
        case .films: return "영상 3개와 음악 2개가 든 ZIP을 선택하세요. 약 200MB의 여유 공간이 필요합니다."
        case .legacy: return "APK에서 안내한 260개 파일 구성의 ZIP을 선택하세요. 약 6GB의 여유 공간이 필요합니다."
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
                        let matches = files.filter { $0.lastPathComponent.lowercased() == "popplehd-v1.0.zip" }
                        guard matches.count == 1, let source = matches.first else {
                            throw Problem(reason: "PoppleHD-V1.0.zip과 .z01~.z08이 바로 보이는 폴더를 선택하세요.")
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

final class Installation: ObservableObject {
    @Published var present = FileManager.default.fileExists(atPath: DataStore.installed.path)
    @Published var edition = DataStore.edition
    @Published var busy = false
    @Published var progress = 0.0
    @Published var item = ""
    @Published var message = ""
    @Published var failed = false
    @Published var cancelling = false
    private var active: Work?
    private let queue = DispatchQueue(label: "ep.files", qos: .userInitiated)
    var directory: URL { DataStore.installed }

    init() {
        queue.async { try? DataStore.prepare() }
    }

    func showError(_ error: Error) {
        message = error.localizedDescription
        failed = true
    }

    func cancel() {
        cancelling = true
        active?.cancel()
    }

    func start(_ zip: URL?) {
        guard !busy, present == (zip == nil) else { return }
        busy = true
        failed = false
        message = ""
        progress = 0
        item = zip == nil ? "파일 검사 준비 중" : "ZIP 열기"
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
            let result = Result { try DataStore.perform(zip: zip, edition: target, work: work) }
            DispatchQueue.main.async {
                self.active = nil
                self.cancelling = false
                self.busy = false
                self.present = FileManager.default.fileExists(atPath: self.directory.path)
                UIApplication.shared.isIdleTimerDisabled = false
                switch result {
                case .success:
                    self.message = "\(target.count)개 파일의 크기와 SHA-256이 모두 일치합니다."
                case .failure(let error) where error is CancellationError:
                    self.message = "작업을 취소했습니다."
                case .failure(let error):
                    self.showError(error)
                }
            }
        }
    }

    func remove() {
        guard !busy, present else { return }
        do {
            try FileManager.default.removeItem(at: directory)
            present = false
            failed = false
            message = "기기 안의 복사본을 지웠습니다."
        } catch { showError(error) }
    }
}
