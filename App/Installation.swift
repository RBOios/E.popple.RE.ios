import Foundation
import SwiftUI
import UIKit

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

    static func perform(zip: URL?, work: Work) throws {
        guard let manifest = Bundle.main.path(forResource: "epfiles", ofType: "tsv") else {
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
                result = Result { try run(url) }
            }
            if let fileError = fileError { throw fileError }
            guard let result = result else { throw Problem(reason: "ZIP 파일을 열 수 없습니다.") }
            try result.get()
            if work.cancelled { throw CancellationError() }
            try fm.moveItem(at: staging, to: installed)
        } else {
            try run(nil)
        }
    }
}

final class Installation: ObservableObject {
    @Published var present = FileManager.default.fileExists(atPath: DataStore.installed.path)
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
        queue.async {
            let result = Result { try DataStore.perform(zip: zip, work: work) }
            DispatchQueue.main.async {
                self.active = nil
                self.cancelling = false
                self.busy = false
                self.present = FileManager.default.fileExists(atPath: self.directory.path)
                UIApplication.shared.isIdleTimerDisabled = false
                switch result {
                case .success:
                    self.message = "260개 파일의 크기와 SHA-256이 모두 일치합니다."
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
