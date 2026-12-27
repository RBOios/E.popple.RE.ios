import AVFoundation
import Combine
import GameController
import SwiftUI
import UIKit

private func rgba(_ bytes: [UInt8], _ w: Int, _ h: Int) -> CGImage? {
    guard let provider = CGDataProvider(data: Data(bytes) as CFData) else { return nil }
    return CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w * 4,
                   space: CGColorSpaceCreateDeviceRGB(),
                   bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                   provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)
}

// Only the user's own Play directory supplies artwork and music.
private func titleFrames(_ play: URL, reduceMotion: Bool) -> [CGImage] {
    guard let file = ep_film_open(play.appendingPathComponent("Scene.pop").path) else { return [] }
    defer { ep_film_close(file) }
    var source = [UInt8](repeating: 0, count: 320*200*4)
    for _ in 0...465 {
        if ep_film_read(file, &source, 256000) != 1 { return [] }
    }
    var order = [UInt8](repeating: 0, count: 240000)
    let path = play.appendingPathComponent("Titlexy.dat").path
    guard !reduceMotion, ep_title_order(path, &order, 240000) == 1 else {
        return [rgba(source, 320, 200)].compactMap { $0 }
    }
    // Map the 25 coordinate groups to a 4:3 opening still.
    var frames = [CGImage]()
    var bytes = [UInt8](repeating: 0, count: 256000)
    for step in 1...25 {
        for i in 0..<64000 {
            let point = ((i / 320) * 480 / 200) * 500 + (i % 320) * 500 / 320
            if order[point] == UInt8(step) {
                let offset = i*4
                for c in 0..<4 { bytes[offset+c] = source[offset+c] }
            }
        }
        if let image = rgba(bytes, 320, 200) { frames.append(image) }
    }
    return frames
}

private final class PracticeSession: ObservableObject {
    enum Page { case title, playing, paused, complete }
    @Published var page = Page.title
    @Published var screen: CGImage?
    @Published var title: CGImage?
    @Published var selected = 0
    @Published var padCount = 0
    @Published var buttons = Set<PadKey>()
    @Published var autoPick = true
    @Published var hiphop = false
    @Published var muted = false
    @Published var notice = ""
    private(set) var game = EPPractice()
    private var pending = Set<PadKey>()
    private var previous = Set<PadKey>()
    private var controllers = [GCController]()
    private var intro = [CGImage]()
    private var revealed = 0
    private var revealStart: TimeInterval = 0
    private var last: TimeInterval = 0
    private var accumulated: TimeInterval = 0
    private var music: AVAudioPlayer?
    private var sounds = [String:AVAudioPlayer]()
    private var audio: URL?
    private var pixels = [UInt8](repeating: 0, count: 384*216*4)
    private var waitForRelease = false
    private let directions: Set<PadKey> = [.left, .right, .up, .down]
    private var now: TimeInterval { ProcessInfo.processInfo.systemUptime }

    func open(_ play: URL, reduceMotion: Bool) {
        audio = play.appendingPathComponent("Remaster/assets/audio")
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .default)
        try? session.setActive(true)
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let frames = titleFrames(play, reduceMotion: reduceMotion)
            DispatchQueue.main.async { [weak self] in
                guard let self = self, self.audio != nil else { return }
                self.intro = frames
                self.revealStart = self.now
                if frames.isEmpty { self.notice = "오프닝 영상을 열 수 없습니다. 폴더를 확인하세요." }
                if self.page == .title { self.sound("TITLE1") }
            }
        }
        refreshControllers()
        previous = allKeys
    }

    func close() {
        music?.stop()
        music = nil
        sounds.values.forEach { $0.stop() }
        sounds.removeAll()
        audio = nil
        intro.removeAll()
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }

    private func sound(_ name: String) {
        guard let audio = audio, !muted else { return }
        if sounds[name] == nil {
            sounds[name] = try? AVAudioPlayer(contentsOf: audio.appendingPathComponent("sfx/\(name).WAV"))
        }
        sounds[name]?.volume = 0.7
        sounds[name]?.currentTime = 0
        sounds[name]?.play()
    }

    private func startMusic() {
        music?.stop()
        guard let audio = audio else { return }
        let folder = hiphop ? "music-hiphop" : "music"
        let path = audio.appendingPathComponent(folder + "/Track03_Stage0-1.wav")
        music = try? AVAudioPlayer(contentsOf: path)
        music?.numberOfLoops = -1
        music?.volume = 0.45
        if !muted && page == .playing { music?.play() }
    }

    func refreshControllers() {
        let live = GCController.controllers().filter { $0.extendedGamepad != nil }
        let wasTwo = controllers.count >= 2
        controllers.removeAll { pad in !live.contains(where: { $0 === pad }) }
        for pad in live where !controllers.contains(where: { $0 === pad }) { controllers.append(pad) }
        padCount = controllers.count
        if page == .playing && game.players == 2 && (padCount == 0 || (wasTwo && padCount == 1)) {
            pause()
        }
    }

    private var allKeys: Set<PadKey> {
        var keys = Set<PadKey>()
        for pad in controllers {
            if let pad = pad.extendedGamepad { keys.formUnion(PadKey.pressed(on: pad)) }
        }
        return keys
    }
    private func pad(_ i: Int) -> Set<PadKey> {
        guard i < controllers.count, let pad = controllers[i].extendedGamepad else { return [] }
        return PadKey.pressed(on: pad)
    }

    func titlePage() {
        page = .title
        music?.stop()
        buttons = []
        pending = []
        notice = ""
        previous = allKeys
        sound("SELECT3")
    }
    func begin(_ players: Int) {
        selected = players-1
        guard players != 2 || padCount > 0 else {
            notice = "둘이서 연습하려면 게임패드를 한 대 이상 연결하세요."
            return
        }
        ep_practice_begin(&game, Int32(players))
        render()
        startMusic()
        resume()
        sound("SELECT2")
    }
    func pause() {
        guard page == .playing else { return }
        page = .paused
        music?.pause()
        buttons = []
        pending = []
        previous = allKeys
    }
    func suspend() {
        pause()
        sounds.values.forEach { $0.stop() }
    }
    func resume() {
        guard game.players == 1 || padCount > 0 else { return }
        notice = ""
        page = .playing
        previous = allKeys
        waitForRelease = true
        last = now
        accumulated = 0
        if !muted { music?.play() }
    }
    func changeTrack() {
        hiphop.toggle()
        startMusic()
    }
    func changeSound() {
        muted.toggle()
        if muted {
            sounds.values.forEach { $0.stop() }
            music?.pause()
        } else {
            if page == .playing { music?.play() }
            sound("BUTTON")
        }
    }
    func touch(_ key: PadKey, _ held: Bool) {
        guard page == .playing else { return }
        if held {
            if buttons.insert(key).inserted { pending.insert(key) }
        } else { buttons.remove(key) }
    }
    func steer(_ keys: Set<PadKey>) {
        let next = buttons.subtracting(directions).union(keys)
        if page == .playing && next != buttons { buttons = next }
    }
    private func bits(_ keys: Set<PadKey>) -> UInt32 {
        var n: UInt32 = 0
        if keys.contains(.left)  { n |= UInt32(EP_LEFT) }
        if keys.contains(.right) { n |= UInt32(EP_RIGHT) }
        if keys.contains(.up)    { n |= UInt32(EP_UP) }
        if keys.contains(.down)  { n |= UInt32(EP_DOWN) }
        if keys.contains(.a)     { n |= UInt32(EP_JUMP) }
        if keys.contains(.x)     { n |= UInt32(EP_HIT) }
        if keys.contains(.b)     { n |= UInt32(EP_SWAP) }
        return n
    }
    private func render() {
        if ep_practice_draw(&game, &pixels, 331776) != 0 { screen = rgba(pixels, 384, 216) }
    }

    func frame(dismiss: () -> Void) {
        let keys = allKeys
        let pressed = keys.subtracting(previous)
        previous = keys
        switch page {
        case .title:
            if revealed < intro.count {
                let index = min(intro.count-1, max(0, Int((now-revealStart)*25)))
                if index+1 > revealed {
                    title = intro[index]
                    revealed = index+1
                    if revealed == intro.count { intro.removeAll() }
                }
            }
            if pressed.contains(.up) || pressed.contains(.down) {
                selected = 1-selected
                notice = ""
                sound("SELECT1")
            }
            if pressed.contains(.a) || pressed.contains(.start) { begin(selected+1) }
            else if pressed.contains(.b) { dismiss() }
        case .paused, .complete:
            if pressed.contains(.b) { titlePage() }
            else if pressed.contains(.a) || pressed.contains(.start) {
                if page == .complete { begin(Int(game.players)) }
                else { resume() }
            }
        case .playing:
            if pressed.contains(.start) || pressed.contains(.select) { pause(); return }
            let time = now
            accumulated += min(0.1, max(0, time-last))
            last = time
            let step = 1.0/60.0
            guard accumulated >= step else { return }
            if keys.isDisjoint(with: [.a, .b, .start]) { waitForRelease = false }
            var one = game.players == 1 ? keys : (padCount >= 2 ? pad(0) : [])
            var two = game.players == 2 ? pad(padCount >= 2 ? 1 : 0) : []
            if waitForRelease { one.subtract([.a,.b]); two.subtract([.a,.b]) }
            one.formUnion(buttons)
            var events: UInt32 = 0
            while accumulated >= step {
                events |= ep_practice_tick(&game, bits(one.union(pending)), bits(two), autoPick ? 1 : 0)
                pending.removeAll()
                accumulated -= step
            }
            if events & UInt32(EP_SOUND_PICK) != 0 { sound("PICKGEM") }
            else if events & UInt32(EP_SOUND_HIT) != 0 { sound("HITM") }
            else if events & UInt32(EP_SOUND_SWING) != 0 { sound("WHIP") }
            if events & UInt32(EP_SOUND_JUMP) != 0 { sound("JUMPS1") }
            if events & UInt32(EP_SOUND_SWAP) != 0 { sound("ITEMCHAN") }
            render()
            if game.score == Int32(EP_GOAL) { page = .complete; music?.pause() }
        }
    }
}

struct PracticeView: View {
    let play: URL
    @Environment(\.dismiss) private var dismiss
    @Environment(\.scenePhase) private var phase
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @StateObject private var session = PracticeSession()
    private let clock = Timer.publish(every: 1.0/60, on: .main, in: .common).autoconnect()
    private let amber = Color(red: 1, green: 0.77, blue: 0.29)
    private let navy = Color(red: 0.038, green: 0.045, blue: 0.105)

    var body: some View {
        GeometryReader { geo in
            ZStack {
                navy.ignoresSafeArea()
                if session.page == .title { menu(geo.size) }
                else {
                    room(geo.size)
                    if session.page != .playing { pausePanel }
                }
            }.frame(width: geo.size.width, height: geo.size.height)
        }
        .preferredColorScheme(.dark)
        .statusBarHidden()
        .onAppear { session.open(play, reduceMotion: reduceMotion) }
        .onChange(of: phase) { state in
            if state != .active { session.suspend() } else { session.refreshControllers() }
        }
        .onChange(of: session.page) { UIApplication.shared.isIdleTimerDisabled = $0 == .playing }
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidConnect)) { _ in session.refreshControllers() }
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidDisconnect)) { _ in session.refreshControllers() }
        .onReceive(clock) { _ in
            if phase == .active { session.frame { dismiss() } }
        }
        .onDisappear {
            session.close()
            UIApplication.shared.isIdleTimerDisabled = false
        }
    }

    private func menu(_ size: CGSize) -> some View {
        let wide = size.width > size.height
        let row = wide ? AnyLayout(HStackLayout(spacing: 0)) : AnyLayout(VStackLayout(spacing: 0))
        return ZStack(alignment: .topLeading) {
            row {
                ZStack {
                    if let image = session.title {
                        Image(decorative: image, scale: 1).interpolation(.none).resizable()
                            .aspectRatio(4.0/3.0, contentMode: .fill)
                    }
                    LinearGradient(colors: [.clear, navy.opacity(0.95)], startPoint: .center,
                                   endPoint: wide ? .trailing : .bottom)
                }
                .frame(width: wide ? size.width*0.5 : size.width, height: wide ? size.height : size.height*0.4)
                .clipped()
                ScrollView {
                    VStack(alignment: .leading, spacing: size.height<450 ? 9 : 17) {
                        Text("ELECTRONIC").tracking(4).font(.system(.subheadline, design: .rounded).bold())
                            .foregroundStyle(amber)
                        Text("POPPLE").font(.system(size: min(76,size.width*0.11,size.height*0.16),
                                                     weight: .black, design: .rounded)).italic()
                            .foregroundStyle(.white).shadow(color: .purple, radius: 0, y: 4)
                        Text("조작 연습  ·  iOS 0.3").font(.subheadline.bold()).foregroundStyle(.mint)
                        choice(0, "혼자 하기", "person.fill")
                        choice(1, "둘이서 하기", "person.2.fill")
                        Text(session.notice.isEmpty ? padHint : session.notice)
                            .foregroundStyle(session.notice.isEmpty ? Color.secondary : amber)
                            .font(.footnote).fixedSize(horizontal: false, vertical: true)
                        Text("연습 전용입니다. 원작 스테이지는 아직 지원하지 않습니다.")
                            .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                    .padding(size.height<450 ? 12 : 22)
                    .frame(maxWidth: 460, minHeight: wide ? size.height : size.height*0.6)
                    .frame(maxWidth: .infinity)
                }
            }
            Button { dismiss() } label: {
                Image(systemName: "xmark").font(.headline).frame(width: 44,height: 44)
                    .background(.black.opacity(0.65), in: Circle())
            }.padding(10).foregroundStyle(.white).accessibilityLabel("닫기")
        }
    }
    private var padHint: String {
        if session.padCount == 0 { return "터치로 혼자 연습할 수 있어요. 둘이서 하려면 게임패드를 연결하세요." }
        return session.padCount == 1 ? "둘이서 하기  ·  1P 터치 / 2P 게임패드" : "둘이서 하기  ·  1P 첫 번째 패드 / 2P 두 번째 패드"
    }
    private func choice(_ index: Int, _ text: String, _ icon: String) -> some View {
        let hot = session.selected == index
        return Button { session.begin(index+1) } label: {
            HStack {
                Image(systemName: icon).frame(width: 28)
                Text(text)
                Spacer()
                Image(systemName: "chevron.right")
            }
            .font(.headline).padding(.horizontal, 16).frame(minHeight: 46)
            .foregroundStyle(hot ? Color.black : Color.white)
            .background(hot ? amber : Color.white.opacity(0.13), in: RoundedRectangle(cornerRadius: 12))
        }
    }
    private func room(_ size: CGSize) -> some View {
        let side = size.height < 470 && size.width > 520
        let padSize = max(80,min(174,side ? size.width*0.175 : min(size.width*0.4,size.height*0.22)))
        let solo = session.game.players == 1
        let w = min(size.width - (side ? padSize*2+12 : 0),
                    max(60,size.height - (side ? 54 : padSize+104))*16/9)
        return VStack(spacing: side ? 2 : 9) {
            HStack(spacing: 10) {
                Text(solo ? (session.game.one.heavy == 0 ? "1P  민" : "1P  맥스") : "1P 민  +  2P 맥스")
                    .foregroundStyle(.mint)
                Spacer()
                Image(systemName: "diamond.fill").foregroundStyle(.purple)
                Text("\(session.game.score) / 5").monospacedDigit()
                Button { session.pause() } label: {
                    Image(systemName: "pause.fill").frame(width: 44,height: 44)
                }.accessibilityLabel("일시 정지")
            }.font(.subheadline.bold()).padding(.horizontal, 12)
            HStack(spacing: 4) {
                if side { stick(padSize) }
                ZStack(alignment: .top) {
                    if let image = session.screen {
                        Image(decorative: image, scale: 1).interpolation(.none).resizable()
                    }
                    Text(session.game.health > 0 ? "과녁 근처에서 X로 공격" :
                            (session.autoPick ? "보라색 구슬 위로 이동" : "구슬 가까이에서 X로 줍기"))
                        .font(.caption.bold()).foregroundStyle(.white)
                        .padding(.horizontal,10).padding(.vertical,4)
                        .background(.black.opacity(0.64),in: Capsule()).padding(.top,5)
                }.frame(width: w, height: w*9/16).clipped()
                if side { actions(padSize) }
            }
            if !side {
                HStack {
                    stick(padSize)
                    Spacer(minLength: 0)
                    actions(padSize)
                }.padding(.horizontal, 14).padding(.top, 6)
            }
        }
    }

    private func stick(_ size: CGFloat) -> some View {
        let x = (session.buttons.contains(.right) ? 1 : 0) - (session.buttons.contains(.left) ? 1 : 0)
        let y = (session.buttons.contains(.down) ? 1 : 0) - (session.buttons.contains(.up) ? 1 : 0)
        return ZStack {
            Circle().fill(.white.opacity(0.09)).overlay(Circle().stroke(.white.opacity(0.18),lineWidth: 2))
            ForEach(0..<4, id: \.self) { i in
                Image(systemName: "chevron.up").font(.caption.bold()).offset(y: -size*0.39)
                    .rotationEffect(.degrees(Double(i)*90))
            }
            Circle().fill(Color.mint.gradient).frame(width: size*0.47)
                .offset(x: CGFloat(x)*size*0.21,y: CGFloat(y)*size*0.21)
        }
        .frame(width: size,height: size).contentShape(Rectangle())
        .gesture(DragGesture(minimumDistance: 0).onChanged { event in
            let dx = event.location.x-size/2, dy = event.location.y-size/2
            let threshold = max(size*0.09,max(abs(dx),abs(dy))*0.4)
            var set = Set<PadKey>()
            if abs(dx)>threshold { set.insert(dx>0 ? .right : .left) }
            if abs(dy)>threshold { set.insert(dy>0 ? .down : .up) }
            session.steer(set)
        }.onEnded { _ in session.steer([]) })
        .accessibilityLabel("이동")
    }
    private func actions(_ size: CGFloat) -> some View {
        ZStack {
            action(.x, "공격", .mint, size).offset(x:-size*0.25)
            action(.a, "점프", amber, size).offset(x:size*0.24,y:size*0.245)
            if session.game.players == 1 {
                action(.b, "교체", .pink, size).offset(x:size*0.24,y:-size*0.245)
            }
        }.frame(width: size,height: size)
    }
    private func action(_ key: PadKey, _ label: String, _ color: Color, _ size: CGFloat) -> some View {
        let pressed = session.buttons.contains(key)
        return VStack(spacing: 0) {
            Text(key.rawValue).font(.system(size: max(16,size*0.15),weight: .black,design: .rounded))
            Text(label).font(.system(size: max(10,size*0.08),weight: .bold))
        }
        .frame(width: max(44,size*0.46),height: max(44,size*0.46))
        .foregroundStyle(Color.black).background(pressed ? Color.white : color, in: Circle())
        .scaleEffect(pressed ? 0.94 : 1).contentShape(Circle())
        .gesture(DragGesture(minimumDistance: 0).onChanged { _ in session.touch(key,true) }
            .onEnded { _ in session.touch(key,false) })
    }

    private var pausePanel: some View {
        let complete = session.page == .complete
        let blocked = session.game.players == 2 && session.padCount == 0
        return ZStack {
            Color.black.opacity(0.84).ignoresSafeArea()
            ScrollView {
                VStack(spacing: 15) {
                    Text(complete ? "연습 완료  ·  5 / 5" : "일시 정지").font(.title2.bold())
                    if blocked { Text("게임패드를 다시 연결하세요.").foregroundStyle(amber) }
                    Button(complete ? "다시 연습" : "계속하기") {
                        if complete { session.begin(Int(session.game.players)) }
                        else { session.resume() }
                    }.disabled(blocked).buttonStyle(.borderedProminent).tint(.mint).foregroundStyle(.black)
                    Toggle("구슬 자동 줍기", isOn: $session.autoPick)
                    HStack {
                        Button(session.hiphop ? "음악  힙합" : "음악  기본") { session.changeTrack() }
                        Spacer()
                        Button(session.muted ? "소리 켜기" : "소리 끄기") { session.changeSound() }
                    }
                    Button("타이틀로 돌아가기") { session.titlePage() }
                }.padding(20).frame(maxWidth: 360).frame(maxWidth: .infinity)
            }.frame(maxHeight: 310)
        }
    }
}
