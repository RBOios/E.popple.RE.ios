import AVFoundation
import SwiftUI

private final class Player: NSObject, ObservableObject, AVAudioPlayerDelegate {
    @Published var playing: URL?
    @Published var error = ""
    private var engine: AVAudioPlayer?

    func stop() {
        engine?.stop()
        engine = nil
        playing = nil
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }
    func toggle(_ url: URL) {
        let active = playing == url
        stop()
        error = ""
        guard !active else { return }
        do {
            let session = AVAudioSession.sharedInstance()
            try session.setCategory(.playback, mode: .default)
            try session.setActive(true)
            let player = try AVAudioPlayer(contentsOf: url)
            player.delegate = self
            engine = player
            if player.play() {
                playing = url
                SessionLog.record("사운드 테스트 재생")
            } else {
                SessionLog.record("사운드 테스트 재생 실패")
                self.error = "재생을 시작하지 못했습니다."
                stop()
            }
        } catch {
            SessionLog.record("사운드 테스트 오류", error: error)
            self.error = error.localizedDescription
            stop()
        }
    }
    func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) {
        if player === engine { stop() }
    }
    func audioPlayerDecodeErrorDidOccur(_ player: AVAudioPlayer, error: Error?) {
        if player === engine {
            SessionLog.record("오디오 디코딩 실패", error: error)
            self.error = "오디오 형식을 확인하세요."
            stop()
        }
    }
}

struct AudioView: View {
    let play: URL
    let filmsOnly: Bool
    @Environment(\.scenePhase) private var scenePhase
    @StateObject private var player = Player()
    @State private var folder = "music"
    @State private var tracks = [URL]()

    private func load() {
        let url = play.appendingPathComponent("Remaster/assets/audio").appendingPathComponent(folder)
        do {
            tracks = try FileManager.default.contentsOfDirectory(at: url, includingPropertiesForKeys: nil)
                .filter { $0.pathExtension.lowercased() == "wav" }
                .sorted { $0.lastPathComponent < $1.lastPathComponent }
            player.error = tracks.isEmpty ? "재생할 WAV 파일을 찾지 못했습니다." : ""
            SessionLog.record("사운드 테스트 · \(folder) · \(tracks.count)개 파일")
        } catch {
            SessionLog.record("사운드 목록 불러오기 실패", error: error)
            tracks = []
            player.error = error.localizedDescription
        }
    }

    var body: some View {
        VStack(spacing: 10) {
            if !filmsOnly {
                Picker("종류", selection: $folder) {
                    Text("기본").tag("music")
                    Text("힙합").tag("music-hiphop")
                    Text("효과음").tag("sfx")
                }.pickerStyle(.segmented).padding(.horizontal)
            }
            if !player.error.isEmpty { Text(player.error).font(.footnote).foregroundColor(.orange) }
            List(tracks, id: \.self) { url in
                Button { player.toggle(url) } label: {
                    HStack(spacing: 14) {
                        Image(systemName: url == player.playing ? "stop.circle.fill" : "play.circle")
                            .font(.title2)
                        Text(url.deletingPathExtension().lastPathComponent.replacingOccurrences(of: "_", with: "  "))
                            .foregroundStyle(.primary)
                    }.padding(.vertical, 4)
                }
            }
        }.navigationTitle("사운드 테스트").navigationBarTitleDisplayMode(.inline)
            .onAppear { load() }
            .onChange(of: folder) { _ in player.stop(); load() }
            .onChange(of: scenePhase) { if $0 != .active { player.stop() } }
            .onDisappear { player.stop() }
    }
}
