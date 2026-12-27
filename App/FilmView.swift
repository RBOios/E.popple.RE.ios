import SwiftUI
import CoreGraphics
import AVFoundation
import Combine
import UIKit

private enum Clip: String, CaseIterable, Identifiable {
    case logo = "Byte.pop"
    case opening = "Scene.pop"
    case ending = "Popple.da6"

    var id: String { rawValue }
    var title: String {
        switch self {
        case .logo: return "로고"
        case .opening: return "오프닝"
        case .ending: return "엔딩"
        }
    }
    var track: String? {
        switch self {
        case .logo: return nil
        case .opening: return "Track02_Opening.wav"
        case .ending: return "Track17_Ending.wav"
        }
    }
}

private final class FilmPlayer: ObservableObject {
    @Published var image: CGImage?
    @Published var playing = false
    @Published var finished = false
    @Published var clip = Clip.logo
    @Published var index = 0
    @Published var count = 0
    @Published var error = ""
    private var source: UnsafeMutableRawPointer?
    private var base: URL?
    private var frameDuration: TimeInterval = 0
    private var started: TimeInterval = 0
    private var offset: TimeInterval = 0
    private var audio: AVAudioPlayer?
    private var pixels = [UInt8](repeating: 0, count: 320 * 200 * 4)
    private let colorSpace = CGColorSpaceCreateDeviceRGB()
    private var now: TimeInterval { ProcessInfo.processInfo.systemUptime }

    deinit { ep_film_close(source) }

    func close() {
        playing = false
        audio?.stop()
        audio = nil
        if let source = source { ep_film_close(source) }
        source = nil
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }

    func load(_ next: Clip, from folder: URL) {
        SessionLog.record("원작 영상 열기 · \(next.title)")
        close()
        base = folder
        clip = next
        image = nil
        count = 0
        index = 0
        offset = 0
        finished = false
        error = ""
        let play = folder
        guard let file = ep_film_open(play.appendingPathComponent(next.rawValue).path) else {
            error = "영상을 열지 못했습니다. 설치 파일을 다시 검증하세요."
            return
        }
        source = file
        count = Int(ep_film_frames(file))
        frameDuration = Double(ep_film_ticks(file)) / 70.0
        if let track = next.track {
            do {
                let session = AVAudioSession.sharedInstance()
                try session.setCategory(.playback, mode: .default)
                try session.setActive(true)
                let music = play.appendingPathComponent("Remaster/assets/audio/music").appendingPathComponent(track)
                let sound = try AVAudioPlayer(contentsOf: music)
                sound.prepareToPlay()
                audio = sound
            } catch { self.error = "배경음악을 열 수 없어 영상만 재생합니다." }
        }
        resume()
    }

    func pause() {
        guard playing else { return }
        offset = max(0, now - started)
        audio?.pause()
        playing = false
    }

    func resume() {
        guard !playing else { return }
        if finished, let base = base {
            load(clip, from: base)
            return
        }
        guard source != nil else { return }
        if let audio = audio {
            audio.currentTime = offset
            if !audio.play() { error = "배경음악을 재생하지 못했습니다." }
        }
        started = now - offset
        playing = true
        step()
    }

    func step() {
        guard playing, let source = source, frameDuration > 0 else { return }
        let elapsed = max(0, now - started)
        let target = min(count, 1 + Int(elapsed / frameDuration))
        if index == count && elapsed >= Double(count) * frameDuration {
            if clip == .logo, let base = base {
                load(.opening, from: base)
            } else {
                close()
                finished = true
            }
            return
        }
        guard index < target else { return }
        // LC frames depend on preceding frames, so catching up must still decode each delta.
        let through = min(index + 6, target)
        for _ in index..<through {
            let code = pixels.withUnsafeMutableBufferPointer { buffer in
                ep_film_read(source, buffer.baseAddress, Int32(buffer.count))
            }
            guard code == 1 else {
                error = "영상 데이터를 읽지 못했습니다."
                close()
                return
            }
        }
        index = through
        let data = Data(pixels) as CFData
        guard let provider = CGDataProvider(data: data),
              let frame = CGImage(width: 320, height: 200, bitsPerComponent: 8, bitsPerPixel: 32,
                                  bytesPerRow: 1280, space: colorSpace,
                                  bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: false,
                                  intent: .defaultIntent) else {
            error = "화면을 표시하지 못했습니다."
            close()
            return
        }
        image = frame
    }
}

struct FilmView: View {
    let play: URL
    @StateObject private var player = FilmPlayer()
    @Environment(\.scenePhase) private var phase
    @Environment(\.verticalSizeClass) private var heightClass
    private let frames = Timer.publish(every: 1.0/60, on: .main, in: .common).autoconnect()

    var body: some View {
        GeometryReader { geo in
            let compact = heightClass == .compact && geo.size.width > geo.size.height
            let layout = compact ? AnyLayout(HStackLayout(spacing: 14)) : AnyLayout(VStackLayout(spacing: 20))
            layout {
                ZStack {
                    Color.black
                    if let frame = player.image {
                        Image(decorative: frame, scale: 1)
                            .interpolation(.none).resizable()
                    }
                }
                .aspectRatio(4.0 / 3.0, contentMode: .fit)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .accessibilityLabel(player.clip.title)
                .contentShape(Rectangle())
                .onTapGesture { toggle() }
                controls.frame(maxWidth: compact ? 270 : 540)
            }
            .padding(compact ? 8 : 16)
            .frame(width: geo.size.width, height: geo.size.height)
        }
        .background(Color.black.ignoresSafeArea())
        .navigationTitle("원작 영상")
        .navigationBarTitleDisplayMode(.inline)
        .onAppear { player.load(.logo, from: play) }
        .onReceive(frames) { _ in player.step() }
        .onChange(of: phase) { if $0 != .active { player.pause() } }
        .onChange(of: player.playing) { UIApplication.shared.isIdleTimerDisabled = $0 }
        .onChange(of: player.error) { message in
            if !message.isEmpty { SessionLog.record("영상 오류 · \(player.clip.title) · \(player.index) 프레임 · \(message)") }
        }
        .onDisappear {
            player.close()
            UIApplication.shared.isIdleTimerDisabled = false
        }
    }

    private func toggle() {
        if player.playing { player.pause() } else { player.resume() }
    }

    private var controls: some View {
        VStack(spacing: 14) {
            HStack {
                ForEach(Clip.allCases) { clip in
                    Button(clip.title) { player.load(clip, from: play) }
                        .font(.subheadline.weight(.semibold))
                        .foregroundStyle(player.clip == clip ? Color.mint : Color.gray)
                        .frame(maxWidth: .infinity, minHeight: 36)
                }
            }
            ProgressView(value: Double(player.index), total: Double(max(1, player.count)))
            HStack(spacing: 20) {
                Button { player.load(player.clip, from: play) } label: {
                    Image(systemName: "arrow.counterclockwise").frame(width: 44, height: 44)
                }.accessibilityLabel("처음부터")
                Button { toggle() } label: {
                    Image(systemName: player.playing ? "pause.circle.fill" : "play.circle.fill").font(.system(size: 44))
                }.accessibilityLabel(player.playing ? "일시 정지" : "재생")
                Text("\(player.index) / \(player.count)").font(.caption.monospacedDigit()).foregroundStyle(.secondary)
            }
            if !player.error.isEmpty {
                Text(player.error).font(.footnote).foregroundStyle(.orange)
            }
        }
    }
}
