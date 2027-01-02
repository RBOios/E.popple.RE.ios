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
    @Published private(set) var menu = TitleMenu()
    private var lastStart = 0
    @Published var padCount = 0
    @Published var buttons = Set<PadKey>()
    @Published private(set) var touchRun = TouchRun()
    var mapTitle: String { state.cliffPhase >= 66 ? "MAPBOSS3" : state.bossPhase > 0 ? "MAPBOSS1" : state.mapIndex == 4 ? "MAP004" : state.mapIndex == 3 ? "MAP003" : state.mapIndex == 2 ? "MAP002" : state.mapIndex == 1 ? "MAP001" : "MAP000" }
    var supportsRun: Bool { inStage && state.pcMotion != 0 }
    @Published var autoPick = true
    @Published var hiphop = false
    @Published var muted = false
    @Published var notice = ""
    private(set) var game = EPPractice()
    private(set) var stage: Stage?
    private(set) var state = EPStageState()
    private(set) var inStage = false
    private var loadingError = ""
    @Published var ready = false
    private var stagePixels = [UInt8](repeating: 0, count: 320*200*4)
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

    func open(_ play: URL, graphics: GraphicsFolder?, reduceMotion: Bool) {
        SessionLog.record("타이틀 열기 · MAP000 불러오기")
        audio = play.appendingPathComponent("Remaster/assets/audio")
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .default)
        try? session.setActive(true)
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let frames = titleFrames(play, reduceMotion: reduceMotion)
            let loaded = Result { try Stage(play: play, graphics: graphics) }
            DispatchQueue.main.async { [weak self] in
                guard let self = self, self.audio != nil else { return }
                switch loaded {
                case .success(let stage):
                    self.stage = stage
                    let map = ep_stage_state(stage.engine)
                    self.state = map
                    self.configureMenu(map)
                    self.stagePixels = [UInt8](repeating: 0, count: stage.width * stage.height * 4)
                    let background = stage.hd ? "HD" : (stage.background == nil ? "기본" : "PNG")
                    if map.pcMotion != 0 { SessionLog.record("MAP000 · PC 이동표 적용 · 달리기 및 공중 공격") }
                    if map.stageEnemies != 0 { SessionLog.record("MAP000 · 첫 맵 적 3종 적용 · Disc1 / Trans1 / Stander1") }
                    SessionLog.record("MAP000 준비 완료 · \(map.mapWidth)×\(map.mapHeight) · 배경 \(background) · 지형 \(map.hasFloor) · 적 \(map.enemies)")
                case .failure(let error):
                    self.loadingError = error.localizedDescription
                    SessionLog.record("MAP000 불러오기 실패", error: error)
                }
                self.ready = true
                self.notice = self.loadingError
                self.intro = frames
                self.revealStart = self.now
                if frames.isEmpty {
                    SessionLog.record("타이틀 영상 불러오기 실패")
                    self.notice = "오프닝 영상을 열 수 없습니다. 폴더를 확인하세요."
                }
                if self.page == .title { self.sound("TITLE1") }
            }
        }
        refreshControllers()
        previous = allKeys
    }

    func close() {
        touchRun.cancelGesture()
        SessionLog.record("타이틀 닫기")
        music?.stop()
        music = nil
        sounds.values.forEach { $0.stop() }
        sounds.removeAll()
        audio = nil
        stage = nil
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
        let track: String
        if inStage && state.bossPhase > 0 { track = "Track05_Boss1.wav" }
        else if inStage && state.cliffPhase >= 79 { track = "Track12_Boss2.wav" }
        else if inStage && state.mapIndex == 4 { track = "Track07_Stage4.wav" }
        else if inStage && state.mapIndex == 3 { track = "Track06_Stage3.wav" }
        else { track = "Track03_Stage0-1.wav" }
        let path = audio.appendingPathComponent(folder + "/" + track)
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

    private func configureMenu(_ map: EPStageState) {
        var points = Set<StartPoint>()
        if map.hasNext == 1 { points.formUnion([.next, .lift]) }
        if map.hasNorth == 1 { points.formUnion([.north, .returnPath]) }
        if map.hasCrossing == 1 { points.insert(.crossing) }
        if map.hasSaws == 1 { points.insert(.rewards) }
        if map.hasIsland == 1 { points.insert(.island) }
        if map.hasWestRoute == 1 { points.insert(.west) }
        if map.hasUpperRoute == 1 { points.insert(.posts) }
        if map.hasTrade == 1 { points.insert(.candy) }
        if map.hasEastRoute == 1 { points.insert(.east) }
        if map.hasRamp == 1 { points.insert(.ramp) }
        if map.hasDiskLift == 1 { points.insert(.disk) }
        if map.hasTerminal == 1 { points.insert(.terminal) }
        if map.hasBoss1 == 1 { points.insert(.boss1) }
        if map.hasMachine == 1 { points.insert(.machine) }
        if map.hasTunnel == 1 { points.insert(.tunnel) }
        if map.hasEncounter == 1 { points.insert(.encounter) }
        if map.hasHeights == 1 { points.insert(.heights) }
        if map.hasCave == 1 { points.insert(.cave) }
        if map.hasSwitches == 1 { points.insert(.switches) }
        if map.hasCliff == 1 { points.insert(.cliff) }
        if map.hasSummit == 1 { points.insert(.summit) }
        if map.hasRainEast == 1 { points.insert(.rainEast) }
        if map.hasRainLower == 1 { points.insert(.rainLower) }
        if map.hasRainKey == 1 { points.insert(.rainDisk) }
        if map.hasRainGate == 1 { points.insert(.rainGate) }
        if map.hasRainBelts == 1 { points.insert(.belts) }
        if map.hasMap3 == 1 { points.insert(.rain) }
        var updated = TitleMenu(points)
        // The player may already have entered training during HD loading.
        if menu.section == .training { _ = updated.select(.open(.training)) }
        if case .play = menu.focus { _ = updated.select(menu.focus) }
        menu = updated
    }

    func choose(_ item: TitleMenu.Item) {
        notice = ""
        if let point = menu.select(item) {
            begin(point.rawValue)
        } else {
            sound("SELECT1")
        }
    }

    func menuBack() {
        if menu.back() {
            notice = loadingError
            sound("SELECT3")
        }
    }

    func titlePage() {
        SessionLog.record("타이틀로 복귀")
        page = .title
        inStage = false
        screen = nil
        music?.stop()
        buttons = []
        touchRun = TouchRun()
        pending = []
        notice = ""
        previous = allKeys
        sound("SELECT3")
    }
    var canRetryUpper: Bool { inStage && (state.mapIndex == 4 || state.mapIndex == 3 || state.bossPhase > 0 || (state.upper != 0 || state.mapIndex == 2) && (state.complete <= 0 || state.crossing == 11 || state.crossing == 19 || state.crossing == 49 || state.crossing == 63 || state.crossing == 76 || state.crossing == 98)) }
    func restart() {
        if canRetryUpper {
            if state.mapIndex == 4 {
                if state.cliffPhase >= 77 {
                    begin(StartPoint.machine.rawValue, heavy: state.hero.heavy, farBank: state.cliffPhase >= 79)
                    return
                }
                if state.cliffPhase >= 66 {
                    begin(StartPoint.tunnel.rawValue, heavy: state.hero.heavy, farBank: state.cliffPhase >= 72)
                    return
                }
                if state.cliffPhase >= 58 {
                    begin(StartPoint.encounter.rawValue, heavy: state.hero.heavy, farBank: state.cliffPhase >= 61)
                    return
                }
                if state.cliffPhase >= 42 {
                    begin(StartPoint.heights.rawValue, heavy: state.hero.heavy, farBank: state.cliffPhase >= 48)
                    return
                }
                if state.cliffPhase >= 29 {
                    begin(StartPoint.cave.rawValue, heavy: state.hero.heavy, farBank: state.cliffPhase >= 34)
                    return
                }
                let trail = state.cliffPhase >= 13
                begin(trail ? StartPoint.switches.rawValue : StartPoint.cliff.rawValue,
                      heavy: state.hero.heavy, farBank: state.cliffPhase >= 27)
                return
            }
            if state.mapIndex == 3 {
                if state.hasSummit == 1 && state.rainPhase >= 50 {
                    begin(StartPoint.summit.rawValue, heavy: state.hero.heavy)
                    return
                }
                if state.hasRainEast == 1 && state.rainPhase >= 39 {
                    begin(StartPoint.rainEast.rawValue, heavy: state.hero.heavy)
                    return
                }
                if state.hasRainLower == 1 && state.rainPhase >= 27 {
                    begin(StartPoint.rainLower.rawValue, heavy: state.hero.heavy)
                    return
                }
                if state.hasRainKey == 1 && state.rainPhase >= 16 {
                    begin(StartPoint.rainDisk.rawValue, heavy: state.hero.heavy)
                    return
                }
                let upper = state.hasRainGate == 1 && state.rainPhase >= 11
                begin(upper ? 20 : (state.rainPhase >= 6 ? 19 : 18), heavy: state.hero.heavy)
                return
            }
            if state.bossPhase > 0 {
                begin(17, heavy: state.hero.heavy)
                return
            }
            if state.hasTerminal == 1 && state.crossing >= 76 {
                begin(16, heavy: state.hero.heavy, farBank: state.crossing >= 90)
                return
            }
            if state.hasDiskLift == 1 && state.crossing >= 63 {
                begin(15, heavy: state.hero.heavy, farBank: state.crossing >= 67)
                return
            }
            if state.hasRamp == 1 && state.crossing >= 49 {
                begin(14, heavy: state.hero.heavy)
                return
            }
            if state.hasEastRoute == 1 && (state.crossing == 19 || state.crossing >= 42) {
                begin(13, heavy: state.hero.heavy)
                return
            }
            if state.hasUpperRoute == 1 && state.crossing >= 30 {
                begin(state.crossing >= 36 ? 10 : 12, heavy: state.hero.heavy)
                return
            }
            if state.hasWestRoute == 1 && state.crossing >= 20 {
                begin(11, heavy: state.hero.heavy, farBank: state.crossing >= 28)
                return
            }
            if state.hasTrade == 1 && state.crossing >= 12 {
                begin(10, heavy: state.hero.heavy)
                return
            }
            if state.hasIsland == 1 && state.crossing >= 8 {
                begin(9, heavy: state.hero.heavy)
                return
            }
            if state.hasSaws == 1 && state.crossing >= 5 {
                begin(8, heavy: state.hero.heavy)
                return
            }
            if state.crossing != 0 {
                begin(7, heavy: state.hero.heavy, farBank: state.crossing >= 3)
                return
            }
            let checkpoint = state.mapIndex == 2 || state.north >= 3 ? 6 : (state.north == 0 ? 4 : 5)
            begin(checkpoint, heavy: state.hero.heavy)
        }
        else { begin(lastStart) }
    }
    func begin(_ index: Int, heavy: Int32 = 0, farBank: Bool = false) {
        guard let point = StartPoint(rawValue: index) else {
            SessionLog.record("시작 위치 오류 · " + String(index))
            notice = "시작 위치를 다시 선택하세요."
            return
        }
        let players = point == .pair ? 2 : 1
        guard players != 2 || padCount > 0 else {
            SessionLog.record("2인 연습 시작 불가 · 게임패드 없음")
            notice = "둘이서 연습하려면 게임패드를 한 대 이상 연결하세요."
            return
        }
        if point.isStage {
            guard let stage = stage else {
                notice = ready ? loadingError : "첫 맵을 준비하고 있습니다."
                return
            }
            SessionLog.record(point.logEntry(farBank: farBank))
            switch point {
            case .first: ep_stage_reset(stage.engine)
            case .next: ep_stage_start_next(stage.engine)
            case .lift: ep_stage_start_upper(stage.engine, heavy)
            case .north: ep_stage_start_north(stage.engine, heavy)
            case .returnPath: ep_stage_start_return(stage.engine, heavy)
            case .crossing: ep_stage_start_crossing(stage.engine, heavy, farBank ? 1 : 0)
            case .rewards: ep_stage_start_rewards(stage.engine, heavy)
            case .island: ep_stage_start_island(stage.engine, heavy)
            case .candy: ep_stage_start_trade(stage.engine, heavy)
            case .west: ep_stage_start_west(stage.engine, heavy, farBank ? 1 : 0)
            case .machine: ep_stage_start_machine(stage.engine, heavy, farBank ? 1 : 0)
            case .tunnel: ep_stage_start_tunnel(stage.engine, heavy, farBank ? 1 : 0)
            case .encounter: ep_stage_start_encounter(stage.engine, heavy, farBank ? 1 : 0)
            case .heights: ep_stage_start_heights(stage.engine, heavy, farBank ? 1 : 0)
            case .cave: ep_stage_start_cave(stage.engine, heavy, farBank ? 1 : 0)
            case .switches: ep_stage_start_switches(stage.engine, heavy, farBank ? 1 : 0)
            case .cliff: ep_stage_start_cliff(stage.engine, heavy)
            case .summit: ep_stage_start_summit(stage.engine, heavy)
            case .rainEast: ep_stage_start_rain_east(stage.engine, heavy)
            case .rainLower: ep_stage_start_rain_lower(stage.engine, heavy)
            case .rainDisk: ep_stage_start_rain_key(stage.engine, heavy)
            case .rainGate: ep_stage_start_rain_gate(stage.engine, heavy)
            case .belts: ep_stage_start_belts(stage.engine, heavy)
            case .rain: ep_stage_start_map3(stage.engine, heavy)
            case .boss1: ep_stage_start_boss1(stage.engine, heavy)
            case .terminal: ep_stage_start_terminal(stage.engine, heavy, farBank ? 1 : 0)
            case .disk: ep_stage_start_disk(stage.engine, heavy, farBank ? 1 : 0)
            case .ramp: ep_stage_start_ramp(stage.engine, heavy)
            case .east: ep_stage_start_east(stage.engine, heavy)
            case .posts: ep_stage_start_posts(stage.engine, heavy)
            case .solo, .pair: return
            }
        } else {
            SessionLog.record(point.logEntry(farBank: farBank))
        }
        lastStart = index
        inStage = point.isStage
        pending = []
        buttons = []
        touchRun.cancelGesture()
        ep_practice_begin(&game, Int32(players))
        render()
        if inStage { SessionLog.record("첫 화면 처리 완료 · " + mapTitle) }
        startMusic()
        resume()
        sound("SELECT2")
    }
    private func logMovement() {
        guard supportsRun else { return }
        SessionLog.record("누적 이동 · 달리기 \(state.runs)회 · 짧은 도약 \(state.shortJumps)회 · 멀리뛰기 \(state.longJumps)회")
    }
    func pause() {
        guard page == .playing else { return }
        logMovement()
        SessionLog.record(inStage ? "\(mapTitle) 일시 정지 · 위치 \(state.hero.x),\(state.hero.y) · 체력 \(state.hero.hp) · 처치 \(state.defeated)" : "연습 일시 정지")
        page = .paused
        music?.pause()
        buttons = []
        touchRun.cancelGesture()
        pending = []
        previous = allKeys
    }
    func suspend() {
        pause()
        sounds.values.forEach { $0.stop() }
    }
    func resume() {
        guard game.players == 1 || padCount > 0 else { return }
        if page == .paused { SessionLog.record("플레이 재개") }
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
        guard page == .playing, next != buttons else { return }
        buttons = next
    }
    func dragRun(_ location: CGPoint, in pad: ActionDiamond) {
        guard page == .playing, supportsRun else { return }
        if touchRun.drag(location, in: pad) && !buttons.isDisjoint(with: [.left, .right]) {
            pending.insert(.a)
        }
    }
    func releaseRun() {
        touchRun.cancelGesture()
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
        if supportsRun && !buttons.isDisjoint(with: [.left, .right]) {
            n |= UInt32(EP_TOUCH_MOVE)
            if touchRun.held { n |= UInt32(EP_TOUCH_RUN) }
        }
        return n
    }
    private func render() {
        if inStage, let stage = stage {
            state = ep_stage_state(stage.engine)
            game.one.heavy = state.hero.heavy
            if ep_stage_draw(stage.engine, &stagePixels, Int32(stage.width * stage.height * 4), stage.background == nil ? 0 : 1) != 0 {
                screen = rgba(stagePixels, stage.width, stage.height)
            }
        } else if ep_practice_draw(&game, &pixels, 331776) != 0 {
            screen = rgba(pixels, 384, 216)
        }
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
                menu.move(up: pressed.contains(.up))
                notice = ""
                sound("SELECT1")
            }
            if pressed.contains(.b) {
                if menu.section == .home { dismiss() } else { menuBack() }
            } else if pressed.contains(.a) || pressed.contains(.start) {
                choose(menu.focus)
            }
        case .paused, .complete:
            if pressed.contains(.b) { titlePage() }
            else if pressed.contains(.a) || pressed.contains(.start) {
                if page == .complete { restart() }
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
                let p1 = bits(one.union(pending))
                if inStage, let stage = stage {
                    events |= ep_stage_tick(stage.engine, p1)
                } else {
                    events |= ep_practice_tick(&game, p1, bits(two), autoPick ? 1 : 0)
                }
                pending.removeAll()
                accumulated -= step
            }
            if events & UInt32(EP_STAGE_DAMAGE) != 0 { sound("HITH") }
            if events & UInt32(EP_STAGE_STAIRS) != 0 {
                sound("EXPLODE")
                SessionLog.record("MAP000 · 동쪽 계단 열림")
            }
            if events & UInt32(EP_STAGE_ARRIVE) != 0 {
                SessionLog.record("MAP000 → MAP001 · 출입구 통과")
                sound("SELECT2")
            }
            if events & UInt32(EP_STAGE_LIFT) != 0 {
                SessionLog.record(stage.map({ ep_stage_state($0.engine).mapIndex }) == 2 ? "MAP002 · 중앙 리프트 작동" : "MAP001 · 첫 리프트 작동")
                sound("ITEMCHAN")
            }
            if events & UInt32(EP_STAGE_NORTH) != 0 {
                SessionLog.record("MAP001 · 북쪽 전투 진입")
            }
            if events & UInt32(EP_STAGE_KEY) != 0 {
                SessionLog.record("MAP001 · 다이오드 16마리 처치 · 북쪽 열쇠 출현")
                sound("ITEMCHAN")
            }
            if events & UInt32(EP_STAGE_RETURN) != 0 {
                SessionLog.record("MAP001 · 북쪽 열쇠 획득")
            }
            if events & UInt32(EP_STAGE_WEST_LIFT) != 0 {
                SessionLog.record(stage.map({ ep_stage_state($0.engine).mapIndex }) == 2 ? "MAP002 · 서쪽 단말기 작동" : "MAP001 · 두 번째 리프트 작동")
                sound("ITEMCHAN")
            }
            if events & UInt32(EP_STAGE_GAP) != 0 {
                SessionLog.record("MAP002 · 트레이서 2마리 처치")
                sound("ITEMCHAN")
            }
            if events & UInt32(EP_STAGE_AMBUSH) != 0 {
                switch stage.map({ ep_stage_state($0.engine).crossing }) ?? 0 {
                case 42: SessionLog.record("MAP002 · 열쇠 보관 후 동쪽 길 진입")
                case 83: SessionLog.record("MAP002 · 서쪽 다이오드 전투")
                case 64: SessionLog.record("MAP002 · 디스크 발판 전투")
                case 65: SessionLog.record("MAP002 · 콘덴서 추가 등장")
                case 73: SessionLog.record("MAP002 · 리프트 위 전투")
                case 47: SessionLog.record("MAP002 · 동쪽 발판 전투")
                case 34: SessionLog.record("MAP002 · 윗길 전투 진입")
                case 29: SessionLog.record("MAP002 · 무너지는 다리 통과")
                case 21: SessionLog.record("MAP002 · 서쪽 디스크 전투")
                case 7: SessionLog.record("MAP002 · 디스크 전투")
                default:
                    let summit = stage.map { ep_stage_state($0.engine).cliffPhase == 61 } ?? false
                    SessionLog.record(summit ? "MAP004 · 동굴 앞 전투 시작" : "MAP002 · 두 번째 발판 전투 시작")
                }
            }
            if events & UInt32(EP_STAGE_LOOT) != 0 {
                let west = stage.map { ep_stage_state($0.engine).crossing == 22 } ?? false
                SessionLog.record(west ? "MAP002 · 서쪽 디스크 전투 완료" : "MAP002 · 회복 아이템과 지뢰 등장")
                sound("ITEMCHAN")
            }
            if inStage, events & UInt32(EP_SOUND_PICK) != 0, let stage = stage {
                let current = ep_stage_state(stage.engine)
                if current.picking == 3 { SessionLog.record("MAP002 · 막대사탕 획득") }
                else if current.picking == 9 { SessionLog.record("MAP003 · 두 번째 디스크 열쇠 획득") }
                else if current.picking == 8 { SessionLog.record("MAP003 · 첫 디스크 열쇠 획득") }
                else if current.picking == 7 { SessionLog.record("MAP002 · 두 번째 디스크 열쇠 획득") }
                else if current.picking == 6 { SessionLog.record("MAP002 · 동쪽 디스크 열쇠 획득") }
                else if current.crossing == 98 { SessionLog.record("MAP002 · 위층 출입구 도착") }
                else if current.crossing == 49 { SessionLog.record("MAP002 · 동쪽 발판 도착") }
                else if current.picking == 4 { SessionLog.record("MAP002 · 특수 열쇠 획득") }
                else if current.pickupNotice > 0, current.picking != 0 {
                    SessionLog.record(current.healed < 0 ? "MAP002 · 지뢰 획득" : "MAP002 · 배터리 획득 · 체력 +\(current.healed)")
                }
            }
            if events & UInt32(EP_STAGE_ISLAND) != 0 {
                SessionLog.record("MAP002 · 디스크 전투 완료 · 징검다리 진입")
            }
            if events & UInt32(EP_STAGE_TALK) != 0 {
                sound("SELECT1")
                if let stage = stage {
                    let current = ep_stage_state(stage.engine)
                    SessionLog.record(current.cliffPhase == 78
                        ? "MAPBOSS3 · 기계실 경보 · \(current.dialogue)/\(current.encounterLines)"
                        : current.cliffPhase == 59
                        ? "MAP004 · 동굴 앞 대화 · \(current.dialogue)/\(current.encounterLines)"
                        : "MAP002 · 아이와 대화 · \(current.dialogue)/6")
                }
            }
            if events & UInt32(EP_STAGE_SAWS) != 0 {
                SessionLog.record("MAP002 · 톱날 다리 도착")
            }
            if events & UInt32(EP_STAGE_MINE) != 0 {
                SessionLog.record("MAP002 · 지뢰 설치")
                sound("ITEMCHAN")
            }
            if events & UInt32(EP_STAGE_THIRD) != 0 {
                SessionLog.record("MAP001 → MAP002 · 출입구 통과")
                sound("SELECT2")
            }
            if events & UInt32(EP_STAGE_UPPER) != 0 {
                SessionLog.record("MAP001 · 윗단 체크포인트 도착")
            }
            if events & UInt32(EP_STAGE_BREAK) != 0 { sound(state.cliffPhase >= 79 ? "EXPLODE" : state.bossPhase > 0 ? "B1BREAK" : "ENEMYDIE") }
            if events & UInt32(EP_SOUND_PICK) != 0 { sound("PICKGEM") }
            else if events & UInt32(EP_SOUND_HIT) != 0 {
                if events & UInt32(EP_STAGE_FINISH) != 0 { sound("HITB") }
                else if events & UInt32(EP_STAGE_HEAVY) != 0 { sound("HITH") }
                else if !inStage || state.pcMotion == 0 || events & UInt32(EP_STAGE_MEDIUM) != 0 { sound("HITM") }
                else { sound("HITS") }
            }
            else if events & UInt32(EP_SOUND_SWING) != 0 { sound("WHIP") }
            if events & UInt32(EP_STAGE_RUN) != 0 { sound(state.hero.heavy == 0 ? "JUMPR1" : "JUMPR2") }
            else if events & UInt32(EP_SOUND_JUMP) != 0 { sound("JUMPS1") }
            if events & UInt32(EP_SOUND_SWAP) != 0 { sound("ITEMCHAN") }
            let previousFans = state.machineMask
            let previousCliff = state.cliffPhase
            let enteredCliff = inStage && state.mapIndex == 3
            render()
            if inStage && previousCliff == 79 && state.machineMask != previousFans {
                SessionLog.record("기계실 팬 파괴 · \(state.defeated)/3 · 남은 체력 \(state.hero.hp)")
            }
            if inStage && state.cliffPhase != previousCliff {
                switch state.cliffPhase {
                case 66: SessionLog.record("MAP004 → MAPBOSS3 · 동굴 진입 · 체력 \(state.hero.hp)")
                case 68, 71, 74: SessionLog.record("동굴 전투 시작 · 남은 적 \(state.remaining)")
                case 72: SessionLog.record("동굴 안쪽 재도전 지점 도착")
                case 76: SessionLog.record("기계실 도착 · 체력 \(state.hero.hp)")
                default: break
                }
            }
            if enteredCliff && state.mapIndex == 4 {
                SessionLog.record("MAP003 → MAP004 · 바위 지대 진입 · 체력 \(state.hero.hp)")
                startMusic()
            }
            if events & UInt32(EP_BOSS_ARRIVE) != 0 {
                SessionLog.record(state.cliffPhase == 79 ? "MAPBOSS3 · 방어 시스템 가동" : "MAP002 → MAPBOSS1 · 보스방 진입")
                startMusic()
            }
            if events & UInt32(EP_MAP3_ARRIVE) != 0 {
                SessionLog.record("MAPBOSS1 → MAP003 · 체력 \(state.hero.hp) · 캐릭터 \(state.hero.heavy == 0 ? "민" : "맥스")")
                startMusic()
            }
            if events & UInt32(EP_BOSS_SLAM) != 0 { sound(state.cliffPhase == 79 ? "ELECBG" : "B1FALL") }
            if events & UInt32(EP_BOSS_CLEAR) != 0 {
                if state.cliffPhase == 80 {
                    SessionLog.record("MAPBOSS3 · 기계실 방어 시스템 정지")
                    music?.stop()
                } else {
                    SessionLog.record("MAPBOSS1 · 하드디스크 격파")
                    sound("B1DIE")
                }
            }
            if (inStage && state.complete != 0) || (!inStage && game.score == Int32(EP_GOAL)) {
                logMovement()
                SessionLog.record(inStage ? "\(mapTitle) 종료 · 체력 \(state.hero.hp) · 처치 \(state.defeated)" : "연습 완료")
                touchRun.cancelGesture()
                page = .complete
                music?.pause()
            }
        }
    }
}

struct PracticeView: View {
    let play: URL
    let graphics: GraphicsFolder?
    @Environment(\.dismiss) private var dismiss
    @Environment(\.scenePhase) private var phase
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @StateObject private var session = PracticeSession()
    @GestureState private var runContact = false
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
        .onAppear { session.open(play, graphics: graphics, reduceMotion: reduceMotion) }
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
                menuPanel(compact: size.height < 520, height: wide ? size.height : size.height * 0.6)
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
    private func menuPanel(compact: Bool, height: CGFloat) -> some View {
        let menu = session.menu
        return VStack(spacing: 0) {
            if menu.section == .home {
                HStack(alignment: .firstTextBaseline) {
                    Text("ELECTRONIC POPPLE")
                        .font(.system(size: compact ? 18 : 24, weight: .black, design: .rounded))
                        .italic().foregroundStyle(.white)
                    Spacer(minLength: 4)
                    Text("v" + SessionLog.version).font(.caption.monospacedDigit().bold()).foregroundStyle(.mint)
                }
                .lineLimit(1).minimumScaleFactor(0.7)
                .padding(.bottom, compact ? 8 : 14)
            } else {
                HStack {
                    Button { session.menuBack() } label: {
                        Label("이전", systemImage: "chevron.left")
                            .font(.subheadline.bold()).frame(minWidth: 60, minHeight: 44)
                            .contentShape(Rectangle())
                    }.foregroundStyle(.mint)
                    Spacer()
                    Text(menu.section.rawValue).font(.headline).foregroundStyle(.white)
                }
            }
            ScrollViewReader { proxy in
                ScrollView {
                    VStack(alignment: .leading, spacing: compact ? 6 : 12) {
                        ForEach(menu.items, id: \.self) { item in
                            menuButton(item).id(item)
                        }
                        if !session.notice.isEmpty {
                            Text(session.notice).font(.footnote).foregroundStyle(amber)
                        } else if menu.section == .training {
                            Text(padHint).font(.footnote).foregroundStyle(.secondary)
                        } else if menu.section == .home && session.ready {
                            Text(graphicsHint).font(.caption).foregroundStyle(.secondary)
                        }
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.bottom, 6)
                }
                .id(menu.section)
                .onChange(of: menu.focus) { item in proxy.scrollTo(item) }
                .onAppear { proxy.scrollTo(menu.focus) }
            }
        }
        .padding(.horizontal, compact ? 12 : 22)
        .padding(.top, compact ? 6 : 16)
        .frame(maxWidth: 460)
        .frame(maxWidth: .infinity)
        .frame(height: height)
    }

    private func menuButton(_ item: TitleMenu.Item) -> some View {
        let hot = session.menu.focus == item
        let disabled = item == .play(.first) && (!session.ready || session.stage == nil)
        let (text, icon) = menuLabel(item)
        let shortcut = session.menu.section == .home && item != .play(.first)
        return Button { session.choose(item) } label: {
            HStack(spacing: 10) {
                Image(systemName: icon).frame(width: 24)
                Text(text).multilineTextAlignment(.leading)
                Spacer(minLength: 0)
                if case .open = item {
                    Image(systemName: "chevron.right").font(.footnote.bold())
                } else if shortcut {
                    Text("최신").font(.caption.bold())
                        .padding(.horizontal, 8).padding(.vertical, 3)
                        .background((hot ? Color.black : Color.mint).opacity(0.15), in: Capsule())
                }
            }
            .font(.headline).padding(.horizontal, 14).padding(.vertical, 6)
            .frame(maxWidth: .infinity, minHeight: 46)
            .foregroundStyle(hot ? Color.black : Color.white)
            .background(hot ? amber : Color.white.opacity(0.13), in: RoundedRectangle(cornerRadius: 12))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain).disabled(disabled).opacity(disabled ? 0.55 : 1)
    }

    private func menuLabel(_ item: TitleMenu.Item) -> (String, String) {
        switch item {
        case .open(let group):
            if group == .three && session.state.hasTunnel == 1 { return ("MAP003 · MAP004 · 동굴", "square.grid.2x2.fill") }
            if group == .three && session.state.hasCliff == 1 { return ("MAP003 · MAP004", "square.grid.2x2.fill") }
            return (group.rawValue, group == .training ? "gamecontroller.fill" : "square.grid.2x2.fill")
        case .play(let point):
            switch point {
            case .first: return (session.ready ? "처음부터 시작" : "준비 중…", "play.fill")
            case .solo: return ("혼자 연습", "person.fill")
            case .pair: return ("둘이서 연습", "person.2.fill")
            case .next: return ("MAP001 입구", "arrow.right.circle.fill")
            case .lift: return ("첫 리프트 위", "arrow.up.to.line")
            case .north: return ("북쪽 전투", "scope")
            case .returnPath: return ("열쇠 획득 후", "key.fill")
            case .crossing: return ("첫 발판 전투", "scope")
            case .rewards: return ("배터리와 지뢰", "gift.fill")
            case .island: return ("디스크 전투 후", "figure.walk")
            case .west: return ("서쪽 길", "arrow.left.circle.fill")
            case .posts: return ("윗길", "arrow.up.left.circle.fill")
            case .candy: return ("사탕 기둥", "gift.fill")
            case .east: return ("동쪽 길", "arrow.up.right.circle.fill")
            case .ramp: return ("컨베이어", "arrow.up.forward.square.fill")
            case .disk: return ("첫 디스크 열쇠 획득 후", "key.fill")
            case .terminal: return ("두 번째 디스크 열쇠 획득 후", "key.2.on.ring.fill")
            case .boss1: return ("첫 보스 · 하드디스크", "internaldrive.fill")
            case .machine: return ("기계실 보스전 · 방어 시스템", "fanblades.fill")
            case .tunnel: return ("MAPBOSS3 · 동굴에서 기계실까지", "mountain.2.fill")
            case .encounter: return ("MAP004 · 동굴 앞 대화와 전투", "bubble.left.and.bubble.right.fill")
            case .heights: return ("MAP004 · 돌기둥과 위층 전투", "arrow.up.forward.square.fill")
            case .cave: return ("MAP004 · 공중전화와 바위 광장", "phone.fill")
            case .switches: return ("MAP004 · 은색 발판과 스위치", "circle.grid.2x2.fill")
            case .cliff: return ("MAP004 · 바위 지대", "mountain.2.fill")
            case .summit: return ("MAP003 · 동쪽 계단", "stairs")
            case .rainEast: return ("MAP003 · 동쪽 컨베이어", "arrow.right.circle.fill")
            case .rainLower: return ("MAP003 · 두 번째 디스크 열쇠", "key.fill")
            case .rainDisk: return ("MAP003 · 첫 디스크 열쇠", "key.fill")
            case .rainGate: return ("MAP003 · 위층 계단", "stairs")
            case .belts: return ("MAP003 · 보라색 컨베이어", "arrow.up.right.circle.fill")
            case .rain: return ("MAP003 · 볼트와 너트", "cloud.rain.fill")
            }
        }
    }
    private func room(_ size: CGSize) -> some View {
        let layout = PlayLayout(size: size, stage: session.inStage, canRun: session.supportsRun)
        let side = layout.side, padSize = layout.stick
        let ratio = layout.ratio, w = layout.sceneWidth
        let solo = session.game.players == 1
        return VStack(spacing: side ? 2 : 9) {
            HStack(spacing: 10) {
                Text(solo ? (session.game.one.heavy == 0 ? "1P  민" : "1P  맥스") : "1P 민  +  2P 맥스")
                    .foregroundStyle(.mint)
                Spacer()
                if session.inStage {
                    stageStats
                } else {
                    Image(systemName: "diamond.fill").foregroundStyle(.purple)
                    Text("\(session.game.score) / 5").monospacedDigit()
                }
                Button { session.pause() } label: {
                    Image(systemName: "pause.fill").frame(width: 44,height: 44)
                }.accessibilityLabel("일시 정지")
            }.font(.subheadline.bold()).padding(.horizontal, 12)
            HStack(alignment: session.inStage ? .bottom : .center, spacing: 4) {
                if side { stick(padSize) }
                ZStack(alignment: .top) {
                    if session.inStage, let map = session.stage?.background {
                        mapLayer(map,width: w,height: w/ratio)
                    }
                    if let image = session.screen {
                        Image(decorative: image, scale: 1).interpolation(.none).resizable()
                    }
                    Text(hint)
                        .font(.caption.bold()).lineLimit(1).minimumScaleFactor(0.7)
                        .foregroundStyle(jumpReady ? Color.black : Color.white)
                        .padding(.horizontal,10).padding(.vertical,4)
                        .background(jumpReady ? Color.mint : Color.black.opacity(0.72),in: Capsule())
                        .padding(.top,5).allowsHitTesting(false)
                }.frame(width: w, height: w/ratio).clipped()
                if side { actions(layout) }
            }
            if !side {
                HStack(spacing: 0) {
                    stick(padSize)
                    Spacer(minLength: 0)
                    actions(layout)
                }.padding(.horizontal, 14).padding(.top, 6)
            }
        }
    }

    private func mapLayer(_ image: CGImage, width: CGFloat, height: CGFloat) -> some View {
        let sx = width/320, sy = height/200
        let state = session.state
        return Image(decorative: image, scale: 1).resizable()
            .frame(width: CGFloat(state.mapWidth)*sx,height: CGFloat(state.mapHeight)*sy)
            .offset(x: -CGFloat(state.cameraX)*sx,y: -CGFloat(state.cameraY)*sy)
            .frame(width: width,height: height,alignment: .topLeading).clipped()
    }

    private var stageStats: some View {
        HStack(spacing: 7) {
            Image(systemName: "heart.fill").foregroundStyle(.pink)
            Text("\(session.state.hero.hp)").monospacedDigit()
            HStack(spacing: 2) {
                ForEach(0..<8, id: \.self) { i in
                    Capsule().fill(i < Int(session.state.hero.hp) ? Color.pink : Color.white.opacity(0.16))
                        .frame(width: 5,height: 12)
                }
            }
            Spacer(minLength: 0)
            if session.state.mines > 0 || session.state.planted != 0 {
                Text(session.state.planted == 1 ? "지뢰 설치됨" : "지뢰 × 1").foregroundStyle(amber)
            }
            if session.state.keyPhase == 3 || session.state.north == 3 {
                Image(systemName: "key.fill").foregroundStyle(amber)
            }
            if session.state.cliffPhase >= 79 {
                Image(systemName: "fanblades.fill").foregroundStyle(amber)
                ProgressView(value: Double(session.state.bossHP), total: 72)
                    .tint(.pink).frame(width: 86)
                Text("\(session.state.defeated) / 3").monospacedDigit()
            } else if session.state.bossPhase > 0 {
                Text("HDD").foregroundStyle(amber)
                ProgressView(value: Double(session.state.bossHP), total: 120)
                    .tint(session.state.bossHP > 60 ? amber : .pink).frame(width: 86)
                Text(String(session.state.bossHP)).monospacedDigit()
            } else if session.state.mapIndex == 2 && session.state.crossing == 0 {
                Text("MAP002").foregroundStyle(amber)
            } else {
                Image(systemName: "scope").foregroundStyle(amber)
                Text("\(session.state.defeated) / \(session.state.enemies)").monospacedDigit()
            }
        }
    }
    private var graphicsHint: String {
        if graphics == nil { return "기본 화면입니다. 홈에서 HD 자료를 연결할 수 있습니다." }
        if !session.ready { return "MAP000 HD 그래픽을 준비하고 있습니다." }
        if session.stage == nil { return "홈에서 HD 자료를 확인하세요." }
        if session.state.hasMachine == 1 { return "HD 1.0.4  ·  MAP000 ~ MAPBOSS3 기계실 보스전" }
        if session.state.hasTunnel == 1 { return "HD 1.0.3  ·  MAP000 ~ MAPBOSS3 기계실 입구" }
        if session.state.hasEncounter == 1 { return "HD 1.0.2  ·  MAP000 ~ MAP004 동굴 입구" }
        if session.state.hasHeights == 1 { return "HD 1.0.1  ·  MAP000 ~ MAP004 위층 바위 길" }
        if session.state.hasCave == 1 { return "HD 1.0.0  ·  MAP000 ~ MAP004 바위 광장" }
        if session.state.hasSwitches == 1 { return "HD 0.9.8  ·  MAP000 ~ MAP004 스위치 방" }
        if session.state.hasCliff == 1 { return "HD 0.9.7  ·  MAP000 ~ MAP004 바위 지대" }
        if session.state.hasSummit == 1 { return "HD 0.9.6  ·  MAP000 ~ MAP003 동쪽 출구" }
        if session.state.hasRainEast == 1 { return "HD 0.9.3  ·  MAP000 ~ MAP003 동쪽 계단" }
        if session.state.hasRainLower == 1 { return "HD 0.9.2  ·  MAP000 ~ MAP003 두 번째 디스크 열쇠" }
        if session.state.hasRainKey == 1 { return "HD 0.9.1  ·  MAP000 ~ MAP003 첫 디스크 열쇠" }
        if session.state.hasRainGate == 1 { return "HD 0.9.0  ·  MAP000 ~ MAP003 위층 출입문" }
        if session.state.hasRainBelts == 1 { return "HD 0.8.9  ·  MAP000 ~ MAP003 위층" }
        if session.state.hasMap3 == 1 { return "HD 0.8.7  ·  MAP000 ~ MAP003 입구" }
        if session.state.hasBoss1 == 1 { return "HD 0.8.6 연결됨  ·  첫 보스 하드디스크에 도전할 수 있어요." }
        if session.state.hasTerminal == 1 { return "HD 0.8.5 연결됨  ·  두 번째 디스크 열쇠로 서쪽 리프트를 작동할 수 있어요." }
        if session.state.hasDiskLift == 1 { return "HD 0.8.4 연결됨  ·  중앙 리프트를 타고 두 번째 디스크 열쇠를 얻을 수 있어요." }
        if session.state.hasRamp == 1 { return "HD 0.8.3 연결됨  ·  컨베이어와 경사로를 지나 디스크 열쇠를 얻을 수 있어요." }
        if session.state.hasEastRoute == 1 { return "HD 0.8.2 연결됨  ·  특수 열쇠를 보관하고 동쪽 발판까지 갈 수 있어요." }
        if session.state.hasUpperRoute == 1 { return "HD 0.8.1 연결됨  ·  윗길에서 사탕을 구해 아이에게 돌아갈 수 있어요." }
        if session.state.hasWestRoute == 1 { return "HD 0.8.0 연결됨  ·  첫 대화 후 서쪽 길과 무너지는 다리를 지나 사탕을 구할 수 있어요." }
        if session.state.hasTrade == 1 { return "HD 0.7.9 연결됨  ·  MAP002 사탕 교환과 특수 열쇠 획득까지 진행할 수 있어요." }
        if session.state.hasIsland == 1 { return "HD 0.7.8 연결됨  ·  MAP002 징검다리와 아이의 첫 대화까지 진행할 수 있어요." }
        if session.state.hasSaws == 1 { return "MAP002  ·  두 번째 발판에서 배터리와 지뢰 가까이 가서 X로 주우세요." }
        if session.state.hasCrossing == 1 { return "HD 0.7.5 연결됨  ·  톱날 다리는 HD 0.7.6 PAK를 선택하세요." }
        if session.state.hasThird == 1 { return "HD 0.7.3 연결됨  ·  MAP002 전투는 홈에서 HD 0.7.6 PAK를 선택하세요." }
        if session.state.hasNorth == 1 { return "HD 0.7.2 연결됨  ·  MAP002에 진입하려면 HD 0.7.6을 선택하세요." }
        if session.state.hasNext == 1 { return "HD 0.7.0 연결됨  ·  북쪽 전투는 홈에서 HD 0.7.6 PAK 또는 폴더를 선택하세요." }
        if session.state.stageEnemies != 0 { return "첫 맵 HD 적용 중 · 다음 맵은 홈에서 0.7.6 HD 자료를 선택하세요." }
        return "MAP000 HD · 첫 맵 적 3종을 적용하려면 홈에서 0.7.6 HD 자료를 선택하세요."
    }
    private var jumpReady: Bool { session.supportsRun && session.state.longJumpReady != 0 }
    private var upperHint: String {
        switch session.state.guide {
        case Int32(EP_GUIDE_DESCEND): return "↓ 아래로 내려가 다리 쪽으로 이동"
        case Int32(EP_GUIDE_ALIGN): return session.state.hero.x > 750 ? "← 왼쪽 다리 입구로 이동" : "→ 오른쪽으로 살짝 이동"
        case Int32(EP_GUIDE_WEST): return session.state.hero.x > 172 ? "← 다리를 건너 은색 리프트로" : "→ 리프트 중앙으로 살짝 이동"
        case Int32(EP_GUIDE_BOARD): return "리프트 앞으로 이동한 뒤 ↑ + A"
        case Int32(EP_GUIDE_RIDE): return session.state.liftHeight >= 558 ? "지금 ↑ + A로 윗단에 점프!" : "↑를 누른 채 리프트가 올라갈 때까지 대기"
        case Int32(EP_GUIDE_EXIT):
            if session.state.hero.y >= 736 { return "↑ 위쪽 문 앞으로 이동" }
            return session.state.hero.x < 65 ? "→ 문 가운데로 이동" : "← 왼쪽의 문으로 들어가세요"
        case Int32(EP_GUIDE_CENTER): return "화살표 방향으로 이동해 발판 중앙에 서세요"
        case Int32(EP_GUIDE_CLIMB): return "위로 이동하다 단차 앞에서 ↑ + A"
        case Int32(EP_GUIDE_CROSS): return "오른쪽 다리로 이동  ·  달리기는 꾹 누르기"
        case Int32(EP_GUIDE_DOWN): return "다리 위쪽이 막혀요  ·  ↓ 살짝 이동"
        case Int32(EP_GUIDE_UP): return "다리 중앙으로 ↑ 살짝 이동"
        case Int32(EP_GUIDE_STEP): return "다리 끝에서 → + A로 단차를 넘으세요"
        case Int32(EP_GUIDE_NORTH): return "위쪽 붉은 발판으로 ↑ + A"
        case Int32(EP_GUIDE_EAST): return "붉은 발판을 따라 오른쪽으로 이동"
        case Int32(EP_GUIDE_ENTRY): return "↑ 북쪽 전투 구역으로 진입"
        default: return session.state.upper == 1 ? "윗단  ·  디스크 두 마리를 X로 공격" : "마지막 디스크에 접근해 X로 공격"
        }
    }
    private var hint: String {
        if !session.inStage {
            return session.game.health > 0 ? "과녁 근처에서 X로 공격" :
                (session.autoPick ? "보라색 구슬 위로 이동" : "구슬 가까이에서 X로 줍기")
        }
        if session.stage?.hd == true {
            let hero = session.state.hero
            if session.state.mapIndex == 4 {
                if session.state.upperFlight == 1 { return "A를 떼고 착지를 기다리세요" }
                switch session.state.cliffPhase {
                case 1: return hero.x < 112 ? "→ 첫 가시밭 앞까지 이동하세요" : "A로 가운데 발판에 점프하세요"
                case 2, 5, 7, 10: return "착지 후 다음 동작을 시작하세요"
                case 4: return hero.x < 284 ? "→ 발판 오른쪽으로 이동하세요" : "A로 두 번째 가시밭을 건너세요"
                case 6 where session.state.defeated == 2: return hero.x < 520 ? "→ 바위 턱까지 이동하세요" : "A로 위쪽 바위에 올라가세요"
                case 12: return "↑ 또는 →를 누른 채 길을 따라 올라가세요"
                case 13 where session.state.pillarJump == 1: return "A를 눌러 다음 발판으로 점프하세요"
                case 13 where session.state.pillarJump == 2: return "A를 떼고 착지를 기다리세요"
                case 13, 19, 21, 26: return "↑를 누른 채 바위 길을 따라 이동하세요"
                case 15, 22: return "A로 왼쪽 은색 발판에 뛰어오르세요"
                case 16, 17, 23...25:
                    return session.state.sinkTicks >= 110 ? "발판이 가라앉아요! 지금 A로 점프" : "착지할 때마다 A를 다시 눌러 건너세요"
                case 27:
                    let bits = session.state.pressedMask
                    let target = bits & 1 == 0 ? "왼쪽" : (bits & 2 == 0 ? "위쪽" : "오른쪽")
                    return "파란 스위치 \(bits.nonzeroBitCount)/3  ·  \(target) 버튼을 밟으세요  ·  X로 유령 밀어내기"
                case 28: return "파란 스위치 3개 작동 완료"
                case 29: return "→ 스위치 방 오른쪽 끝으로 이동하세요"
                case 30: return "A로 오른쪽 은색 발판에 점프하세요"
                case 31, 32:
                    return session.state.sinkTicks >= 110 ? "발판이 가라앉아요! 지금 A로 점프" : "착지한 뒤 A를 다시 눌러 오른쪽으로 건너세요"
                case 33: return "↑ 공중전화까지 올라가세요"
                case 34: return "공중전화 도착  ·  A로 위쪽 길에 점프하세요"
                case 35: return "↑를 눌러 바위 광장으로 이동하세요"
                case 36: return "A로 금속판이 있는 단상에 올라가세요"
                case 37: return "→ 바위 가까이에서 X로 공격  ·  남은 타격 \(session.state.rockHP)회"
                case 38: return "→ 오른쪽으로 이동해 배터리를 챙기세요"
                case 39: return "A로 광장에 내려가세요"
                case 40: return "X로 공격  ·  느낌표가 뜨면 A로 피하세요"
                case 41: return "광장의 적을 모두 물리쳤어요"
                case 42: return "→ 광장 오른쪽의 가시 앞까지 이동하세요"
                case 43: return "A로 가시를 뛰어넘으세요"
                case 44: return "↑ 금속판을 지나 돌기둥 앞까지 이동하세요"
                case 45, 46, 47: return "착지할 때마다 A를 다시 눌러 위층으로 올라가세요"
                case 48: return "← 위층에 도착했어요  ·  왼쪽으로 이동하세요"
                case 49, 52: return "X로 공격  ·  바나나 껍질은 A로 피하세요"
                case 50: return "← 은색 기둥 앞까지 이동하세요"
                case 51: return "A로 왼쪽 가시를 뛰어넘으세요"
                case 53: return "← 왼쪽 끝 돌계단으로 이동하세요"
                case 54, 55: return "A로 다음 돌계단에 올라가세요"
                case 56: return "→ 바위 길을 따라 이동하세요"
                case 57: return "위층 바위 길에 도착했어요"
                case 58: return "→ 검을 든 상대에게 다가가세요"
                case 59: return "대화 \(session.state.dialogue)/\(session.state.encounterLines)  ·  A 또는 X로 계속"
                case 60: return "양쪽에서 적이 다가옵니다"
                case 61: return "X로 공격  ·  가시는 위쪽으로 피하거나 A로 점프"
                case 62: return "↑ 동굴 아래 발판까지 이동하세요"
                case 63: return "A로 동굴 앞 단상에 올라가세요"
                case 64: return "↑ 동굴 문으로 이동하세요"
                case 65: return "동굴 문이 열립니다"
                case 66, 69, 72:
                    let rock = (session.state.cliffPhase - 66) / 3 + 1
                    return session.state.tunnelReach == 1
                        ? "바위 \(rock)/3  ·  X로 부수세요  ·  남은 타격 \(session.state.rockHP)회"
                        : "→ 동굴 안쪽 바위로 이동하세요  ·  \(rock)/3"
                case 67, 70, 73: return "바위가 무너집니다"
                case 68, 71, 74: return "X로 공격  ·  느낌표가 뜨면 A로 점프해 피하세요"
                case 75: return hero.x < 1190 ? "→ 기계실로 이동  ·  길 끝에 배터리가 있어요" : "→ 기계실로 들어가세요"
                case 76, 77: return "기계실에 도착했어요"
                case 78: return "기계실 경보  ·  A 또는 X로 넘기기"
                case 79:
                    let fans = session.state.machineMask
                    if session.state.beamCue == 3 { return "빨간 팬에서 방전  ·  뒤로 물러나거나 A로 점프하세요" }
                    if session.state.beamCue == 1 { return "빔 예고  ·  점선에서 벗어나거나 A로 점프하세요" }
                    if hero.x < 1596 { return "→ 오른쪽 벽의 팬 세 개를 부수세요" }
                    if fans & 1 != 0 { return hero.y >= 224 ? "↑ 위로 이동한 뒤 A로 점프하고 X" : "위쪽 팬  ·  A로 점프한 뒤 X로 공격" }
                    if fans & 2 != 0 { return hero.y >= 220 ? "↑ 가운데로 이동한 뒤 X" : "가운데 팬  ·  오른쪽을 보고 X로 공격" }
                    return hero.y < 220 ? "↓ 아래쪽 팬으로 이동한 뒤 X" : "아래쪽 팬  ·  오른쪽을 보고 X로 공격"
                case 80: return "방어 시스템 정지"
                case 9: return hero.x < 772 ? "→ 절벽 끝으로 이동하세요" : "A로 오른쪽 아래 발판에 내려가세요"
                default: return "X로 공격  ·  느낌표가 나타나면 A로 회피"
                }
            }
            if session.state.mapIndex == 3 {
                switch session.state.rainPhase {
                case 1: return "→ 오른쪽으로 계단을 내려가세요"
                case 2: return "볼트 첫 무리  ·  ↑↓로 줄을 맞추고 X로 공격"
                case 3: return "→ 오른쪽으로 이동해 두 번째 볼트 무리와 싸우세요"
                case 4: return "너트  ·  공격 표시가 뜨면 A로 점프하세요"
                case 6: return "A로 보라색 컨베이어에 올라타세요"
                case 7, 10: return "자동 이동  ·  → 가속  ·  ← 누르는 동안 정지"
                case 8: return "트랜스 두 마리  ·  ↑↓로 줄을 맞추고 X로 공격"
                case 9: return hero.x <= 510 && hero.y <= 995 ? "A로 긴 컨베이어에 올라타세요" : "↖ 왼쪽 위의 노란 표시로 이동하세요"
                case 11: return session.state.hasRainGate == 1 ? "← 왼쪽에서 올라오는 너트를 X로 공격하세요" : "위층 도착"
                case 12: return "→ 오른쪽 계단을 따라 이동하세요"
                case 13: return "볼트 다섯 마리  ·  ↑↓로 줄을 맞추고 X로 공격"
                case 14: return "출입문 앞 너트  ·  공격 표시가 뜨면 A로 점프"
                case 15:
                    if hero.x < 1100 { return "→ 노란 표시가 있는 출입문으로 이동하세요" }
                    if hero.x > 1139 { return "← 출입문 앞으로 돌아오세요" }
                    return "↑ 위로 이동해 출입문에 도착하세요"
                case 16:
                    if session.state.hasRainKey == 0 { return "위층 출입문 도착" }
                    return hero.x < 1168 ? "→ 출입문 오른쪽의 노란 표시로 이동하세요" : "A로 아래쪽 발판에 내려가세요"
                case 17: return "아래쪽 발판으로 이동 중"
                case 18: return "→ 오른쪽으로 이동해 볼트를 유인하세요"
                case 19: return "볼트 1차  ·  X를 길게 눌러 연속 공격"
                case 20: return "볼트 2차  ·  ↑↓로 줄을 맞추고 X로 공격"
                case 21:
                    if hero.x < 1350 { return "→ 노란 표시까지 이동하세요" }
                    if hero.x > 1410 { return "← 노란 표시까지 돌아오세요" }
                    return "A로 위쪽 발판에 올라가세요"
                case 22, 24: return "발판으로 점프 중"
                case 23: return "A를 한 번 더 눌러 콘덴서에게 가세요"
                case 25: return "콘덴서가 디스크 열쇠를 꺼내고 있어요"
                case 26:
                    if session.state.picking == 8 { return "첫 디스크 열쇠 줍는 중" }
                    if hero.y > 881 { return "↑ 디스크 열쇠 가까이 이동하세요" }
                    if hero.x < 1447 { return "→ 반짝이는 열쇠로 다가가세요" }
                    if hero.x > 1487 { return "← 반짝이는 열쇠로 다가가세요" }
                    return session.state.pickupTarget == 8 ? "X로 첫 디스크 열쇠 줍기" : "착지 후 X로 열쇠를 주우세요"
                case 27:
                    if session.state.hasRainLower == 0 { return "첫 디스크 열쇠 획득" }
                    return hero.x > 1450 ? "← 왼쪽 발판 끝으로 이동하세요" : "A로 왼쪽 기둥에 내려가세요"
                case 28, 30, 32, 34, 36: return "아래 발판으로 점프 중"
                case 29: return "A를 다시 눌러 넓은 발판으로 내려가세요"
                case 31: return hero.x > 1260 ? "← 왼쪽 끝의 노란 표시로 이동하세요" : "A로 아래 계단에 내려가세요"
                case 33: return "A로 아래층 통로에 내려가세요"
                case 35:
                    if hero.x > 1145 { return "← 노란 표시로 이동하세요" }
                    if hero.x < 1096 { return "→ 노란 표시로 돌아오세요" }
                    return "A로 아래쪽의 작은 발판으로 내려가세요"
                case 37: return "아래층 이벤트  ·  X로 건너뛰기"
                case 38:
                    if session.state.picking == 9 { return "두 번째 디스크 열쇠 줍는 중" }
                    if hero.x > 1111 { return "← 은색 열쇠에 다가가세요" }
                    return session.state.pickupTarget == 9 ? "X로 두 번째 디스크 열쇠 줍기" : "착지 후 X로 열쇠를 주우세요"
                case 39:
                    if session.state.hasRainEast == 0 { return "두 번째 디스크 열쇠 획득" }
                    return hero.x < 1136 ? "→ 오른쪽 노란 표시로 이동하세요" : "A로 첫 컨베이어에 올라가세요"
                case 40, 42, 44: return "건너편으로 점프 중"
                case 41, 43:
                    let first = session.state.rainPhase == 41
                    if hero.x < (first ? 1220 : 1414) { return "자동 이동  ·  → 가속  ·  ← 정지" }
                    return first ? "A로 두 번째 컨베이어에 올라가세요" : "A로 건너편 넓은 발판에 착지하세요"
                case 45: return "모터  ·  X로 공격하고 경고가 뜨면 A로 점프"
                case 46: return "→ 오른쪽의 너트 두 마리에게 다가가세요"
                case 47: return "너트 두 마리  ·  ↑↓로 줄을 맞추고 X로 공격"
                case 48: return "볼트 다섯 마리  ·  X를 길게 눌러 연속 공격"
                case 49: return "→ 노란 표시가 있는 동쪽 계단으로 이동하세요"
                case 50: return session.state.hasSummit == 1 ? "↑를 누른 채 계단을 따라 올라가세요" : "동쪽 계단 도착"
                case 51: return "철조망 앞 너트 두 마리  ·  X로 공격하세요"
                case 52: return "볼트 다섯 마리  ·  X를 길게 눌러 연속 공격"
                case 53: return hero.x < 2096 ? "→ 철조망 앞 노란 표시까지 이동하세요" : "A로 위쪽 발판에 뛰어오르세요"
                case 54, 57, 59, 61: return "위쪽 발판으로 점프 중"
                case 55: return "트랜스 두 마리  ·  X로 공격하세요"
                case 56: return hero.x < 2210 ? "→ 높은 계단 앞으로 이동하세요" : "A로 첫 단에 올라가세요"
                case 58, 60: return "A를 다시 눌러 다음 단으로 올라가세요"
                case 62: return hero.x < 2410 ? "→ 오른쪽 은색 출구로 이동하세요" : "↑로 출구에 들어가세요"
                case 63: return "동쪽 출구 도착"
                default: return "→ 보라색 컨베이어 앞까지 이동하세요"
                }
            }
            if session.state.passage == 5 { return "하드디스크 보스방으로 이동 중" }
            if session.state.bossPhase > 0 {
                switch session.state.bossPhase {
                case 1: return "첫 보스  ·  하드디스크"
                case 3: return "주먹이 날아와요!  ↑↓로 피하거나 A로 점프"
                case 4: return "착지 표시가 작아지면 A로 점프"
                case 5: return "지금 X로 연속 공격!"
                case 6: return "덮개 파손  ·  다음 공격에 대비하세요"
                case 7: return "하드디스크 격파!"
                default: return "보스와 높이를 맞추고 X로 공격"
                }
            }
            if session.state.passage == 1 { return "MAP000 통과  ·  MAP001로 이동 중" }
            if session.state.passage == 2 { return "MAP001  ·  첫 리프트로 가세요" }
            if session.state.passage == 3 { return "두 번째 리프트 통과  ·  MAP002로 이동 중" }
            if session.state.passage == 4 { return "MAP002  ·  입구 도착" }
            if session.state.mapIndex == 2 {
                switch session.state.crossing {
                case 1 where session.state.guide == Int32(EP_GUIDE_FIGHT):
                    return "트레이서 둘을 X로 공격하세요"
                case 2:
                    if hero.y > 1375 { return "↑ 살짝 위로 가면 건너기 쉬워요" }
                    return "→ 달리기를 누른 채 발판 끝에서 A로 밀기"
                case 3: return "착지 성공  ·  오른쪽으로 더 이동하세요"
                case 4: return "두 번째 발판  ·  적 세 마리를 쓰러뜨리세요"
                case 5:
                    if session.state.hasSaws == 0 { return "두 번째 발판 전투 완료" }
                    if session.state.pickupNotice > 0 && (session.state.pickupTarget == 0 || session.state.pickupNotice > 32) {
                        let gain = session.state.healed
                        if gain < 0 { return "지뢰 1개 획득" }
                        return gain == 0 ? "배터리 획득  ·  체력 최대" : "배터리 획득  ·  체력 +\(gain)"
                    }
                    if session.state.picking != 0 { return "줍는 중" }
                    if session.state.pickupTarget == 1 { return "X로 H 배터리 줍기" }
                    if session.state.pickupTarget == 2 { return "X로 지뢰 줍기" }
                    if session.state.drops & 1 != 0 { return "H 배터리 가까이에서 X로 줍기" }
                    if session.state.drops & 2 != 0 { return "지뢰 가까이에서 X로 줍기" }
                    if hero.x < 734 { return "→ 발판 오른쪽 끝으로 이동" }
                    return hero.y > 1340 ? "↑ 발판 위쪽 끝으로 이동" : "↑ 를 누른 채 A로 톱날 다리에 오르세요"
                case 6: return "톱날이 들어가면 → 달리기 또는 A로 점프"
                case 7: return session.state.mines > 0 ? "↓ + X로 지뢰 설치  ·  X로 공격" : "디스크와 높이를 맞추고 X로 공격하세요"
                case 8, 14:
                    if session.state.tradeAction == 3 { return "X로 아이에게 막대사탕 건네기" }
                    if session.state.crossing == 14 && hero.x >= 1440 { return "아이 옆으로 이동하세요" }
                    if session.state.hasIsland == 0 { return "디스크 전투 완료  ·  HD 0.7.8에서 계속" }
                    if hero.x < 1130 { return "→ 오른쪽 징검다리로 이동하세요" }
                    if hero.x >= 1392 { return "→ 아이에게 다가가세요" }
                    if hero.z != 0 { return "→ 오른쪽을 계속 누르세요" }
                    if hero.y < 1296 { return "↓ 조금 내려가서 작은 발판과 나란히 서세요" }
                    if hero.y > 1311 { return "↑ 조금 올라가서 작은 발판과 나란히 서세요" }
                    if hero.x < 1248 { return "→ 발판 끝까지 걸어가세요" }
                    if hero.x < 1280 { return "→ 누른 채 A로 작은 발판까지 점프" }
                    return "→ 작은 발판 끝에서 A로 한 번 더 점프"
                case 9, 15: return "아이에게 다가가는 중"
                case 10, 16: return "대화 \(session.state.dialogue)/6  ·  X 또는 A로 계속"
                case 11:
                    if session.state.hasTrade == 0 { return "아이와 첫 대화 완료" }
                    if session.state.tradeAction == 1 { return "X로 사탕 기둥까지 바로 이동  ·  중간 경로 생략" }
                    if hero.z != 0 { return "← 왼쪽을 계속 누르세요" }
                    if hero.y > 1311 { return "↑ 작은 발판과 나란히 서세요" }
                    if hero.y < 1296 { return "↓ 작은 발판과 나란히 서세요" }
                    return hero.x < 1280 ? "← 디스크 전투 지점으로 이동" : "← 왼쪽 끝에서 A로 점프"
                case 12, 13:
                    if session.state.picking != 0 { return "막대사탕 줍는 중" }
                    if session.state.hasUpperRoute == 1 && session.state.candy == 1 { return "사탕 획득  ·  A로 한 단씩 내려가세요" }
                    if session.state.candy == 1 { return "막대사탕 획득  ·  X로 징검다리까지 바로 이동" }
                    return session.state.pickupTarget == 3 ? "X로 막대사탕 줍기" : "A를 한 번씩 눌러 기둥 두 단 오르기"
                case 17: return "아이가 선물을 꺼내고 있어요"
                case 18:
                    if session.state.picking == 4 { return "특수 열쇠 줍는 중" }
                    if session.state.pickupTarget == 4 { return "X로 특수 열쇠 줍기" }
                    if hero.y > 1320 { return "↑ 아이 앞의 열쇠와 나란히 서세요" }
                    if hero.y < 1280 { return "↓ 아이 앞의 열쇠와 나란히 서세요" }
                    return hero.x < 1566 ? "→ 열쇠 가까이 가세요" : "← 열쇠 가까이 가세요"
                case 19:
                    if session.state.hasEastRoute == 0 { return "특수 열쇠 획득" }
                    if session.state.tradeAction == 4 { return "X로 다리 건너편 갈림길로 이동" }
                    if hero.y > 1311 { return "↑ 징검다리와 나란히 서세요" }
                    if hero.y < 1296 { return "↓ 징검다리와 나란히 서세요" }
                    if hero.z != 0 { return "← 왼쪽을 계속 누르세요" }
                    if hero.x > 1412 { return "특수 열쇠 보관  ·  ← 왼쪽 끝까지 걸어가세요" }
                    if hero.x >= 1384 { return "← 누른 채 A로 작은 발판에 점프" }
                    if hero.x > 1300 { return "← 작은 발판 왼쪽 끝까지 걸어가세요" }
                    return hero.x > 1268 ? "← 누른 채 A로 한 번 더 점프" : "← 갈림길 표시까지 이동하세요"
                case 42: return "→ 오른쪽으로 이동해 트레이서를 X로 공격"
                case 43:
                    if hero.y < 1108 { return "↓ 기둥 앞쪽으로 조금 내려오세요" }
                    return hero.x < 1370 ? "→ 오른쪽 끝의 기둥으로 이동" : "A로 금색 표시를 따라 올라가세요"
                case 44, 45, 46: return "A를 한 번씩 눌러 동쪽 발판에 오르세요"
                case 47: return "적과 높이를 맞춰 X로 세 마리 처치"
                case 48: return hero.y > 1072 ? "↑ 오른쪽 위 금색 표시로 이동" : "→ 오른쪽 끝 금색 표시로 이동"
                case 49: return session.state.hasRamp == 1 ? "A로 컨베이어에 올라가세요" : "동쪽 발판 도착  ·  특수 열쇠 보관"
                case 50:
                    if session.state.jumpWarning == 1 { return "지금 A로 콘덴서를 뛰어넘으세요!" }
                    if session.state.routeJump == 1 { return "A를 꾹 눌러 기둥 계단을 올라가세요" }
                    if hero.x >= 2028 && hero.y < 1024 { return "↓ 조금 내려와 오른쪽 기둥으로 가세요" }
                    if hero.x >= 1980 { return "→ 오른쪽 기둥 아래로 이동" }
                    if hero.x < 1690 { return "→ 달리기를 누른 채 경사로를 오르세요" }
                    return "콘덴서가 다가오면 A로 뛰어넘으세요"
                case 51...59: return "A를 계속 누르면 한 단씩 올라가요"
                case 61:
                    if hero.y > 904 { return "↑ 위쪽 디스크 열쇠에 다가가세요" }
                    if hero.x > 1993 { return "← 파란 발판 앞으로 가세요" }
                    if hero.x < 1937 { return "→ 파란 발판 앞으로 가세요" }
                    return "A로 파란 발판에 올라가세요"
                case 62: return session.state.picking == 6 ? "디스크 열쇠 줍는 중" : "X로 디스크 열쇠 줍기"
                case 63: return session.state.hasDiskLift == 1 ? "A로 내려가 열쇠 발판 전투 시작" : "동쪽 디스크 열쇠 획득"
                case 64, 65: return "X를 계속 눌러 양쪽의 적을 처치하세요"
                case 66: return "X를 다시 눌러 중앙 리프트 앞으로 이동"
                case 67:
                    if hero.x > 1062 { return "← 왼쪽 리프트 앞으로 이동" }
                    if hero.x < 1002 { return "→ 오른쪽 리프트 앞으로 이동" }
                    if hero.y > 1068 { return "↑ 리프트에 조금 더 다가가세요" }
                    return "A로 리프트에 올라가세요"
                case 68: return "X로 동쪽 디스크 열쇠 넣기"
                case 69...72: return session.state.liftHeight < 770 ? "리프트 상승 중" : "A를 꾹 눌러 기둥을 오르세요"
                case 73: return "X로 위층의 적 두 마리 처치"
                case 74: return hero.x < 1040 ? "→ 오른쪽 열쇠 앞으로 이동" : "A로 열쇠 발판에 올라가세요"
                case 75: return session.state.picking == 7 ? "두 번째 디스크 열쇠 줍는 중" : "X로 두 번째 디스크 열쇠 줍기"
                case 76: return session.state.hasTerminal == 1 ? "A를 꾹 눌러 왼쪽 기둥으로 내려가세요" : "두 번째 디스크 열쇠 획득"
                case 77...82: return "A를 계속 눌러 서쪽 전투 발판으로 이동"
                case 83: return "X를 눌러 다이오드 네 마리 처치"
                case 84: return hero.x > 610 ? "← 해골 표지판 아래로 이동" : "A를 꾹 눌러 톱날 다리로 건너세요"
                case 85...88: return "A를 계속 눌러 왼쪽으로 건너세요"
                case 89, 90:
                    if session.state.tradeAction == 7 { return "X로 두 번째 디스크 열쇠 넣기" }
                    if session.state.crossing == 90 && hero.x >= 264 { return "A를 꾹 눌러 리프트로 돌아가세요" }
                    if session.state.jumpWarning == 1 { return "지금 A로 톱날을 뛰어넘으세요!" }
                    return session.state.crossing == 89 ? "← 달리다가 A로 톱날 점프 · 왼쪽 단말기로" : "→ 달리다가 A로 톱날 점프 · 리프트로"
                case 91...95: return "A를 계속 눌러 리프트에 올라가세요"
                case 96: return "서쪽 리프트 상승 중"
                case 97: return "A로 위층 출입구에 올라가세요"
                case 98: return session.state.hasBoss1 == 1 ? "↑ 위로 밀어 첫 보스방 진입" : "위층 출입구 도착"
                case 20:
                    if hero.x <= 780 { return "A로 왼쪽 발판에 오르세요" }
                    if hero.y >= 1296 { return "↑ 톱날 다리와 나란히 서세요" }
                    if hero.y < 1264 && hero.x > 1100 { return "↓ 초록 기둥 아래로 조금 내려가세요" }
                    return "← 톱날을 피해 왼쪽 끝까지 이동"
                case 21: return "서쪽 디스크 두 마리와 높이를 맞춰 X로 공격"
                case 22:
                    if session.state.picking == 5 { return "배터리 줍는 중" }
                    if session.state.pickupTarget == 5 { return "X로 배터리 줍기  ·  A로 위쪽 발판 오르기" }
                    if session.state.pickupNotice > 0 { return session.state.healed > 0 ? "체력 +\(session.state.healed)  ·  A로 올라가기" : "체력 최대  ·  A로 올라가기" }
                    if hero.x < 642 { return "→ 발판 오른쪽으로 이동" }
                    if hero.y < 1256 { return "↓ 배터리 아래로 이동하거나 A로 올라가기" }
                    return "배터리 가까이에서 X  ·  A로 위쪽 발판 오르기"
                case 23: return "A로 한 단 더 올라가세요"
                case 24: return "A로 작은 기둥까지 점프"
                case 25, 26, 27: return "A를 한 번씩 눌러 분홍 계단 오르기"
                case 28:
                    if hero.z < 0 { return "다리가 무너졌어요  ·  계단 끝에서 재시도" }
                    if session.state.bridgeAge > 0 { return "→ 멈추지 말고 달리세요!" }
                    return "→ 달리기 버튼을 누른 채 다리를 건너세요"
                case 29: return "다리 건너편 경비와 높이를 맞춰 X로 공격"
                case 30:
                    if session.state.hasUpperRoute == 0 { return "X로 사탕 기둥까지 바로 이동  ·  남은 경로 생략" }
                    if hero.x > 1208 { return "← 왼쪽 기둥 앞으로 이동하세요" }
                    if hero.y > 1112 { return "↑ 기둥 가까이 이동하세요" }
                    return "A로 금색 표시가 있는 기둥에 오르세요"
                case 31, 32: return "A로 기둥을 한 단씩 올라가세요"
                case 33: return "A로 왼쪽 윗길에 올라가세요"
                case 34: return "← 왼쪽으로 이동해 적 두 마리를 X로 처치하세요"
                case 35:
                    if hero.x > 979 { return "← 왼쪽 사탕 기둥으로 이동하세요" }
                    if hero.x < 915 { return "→ 오른쪽 사탕 기둥으로 이동하세요" }
                    if hero.y > 1064 { return "↑ 기둥에 조금 더 가까이 가세요" }
                    return "A로 사탕 기둥에 올라가세요"
                case 36:
                    return hero.x < 1096 ? "→ 오른쪽 끝의 기둥으로 돌아가세요" : "A로 오른쪽 기둥에 내려가세요"
                case 37, 38, 39: return "A로 기둥을 한 단씩 내려가세요"
                case 40:
                    if hero.y < 1116 { return "↓ 발판 아래쪽 가장자리로 이동하세요" }
                    return "A로 징검다리 앞까지 뛰어내리세요"
                case 41: return "A로 윗길에 내려선 뒤 오른쪽으로 이동하세요"
                default: break
                }
                if session.state.guide == Int32(EP_GUIDE_DESCEND) { return "↓ 아래로 살짝 내려오세요" }
                return hero.x < 212 || hero.x > 259 ? "→ 오른쪽의 붉은 발판으로 이동" : "단차 앞에서 → + A"
            }
            if session.state.north == 1 {
                return session.state.phase == 1 ? "X로 공격  ·  느낌표가 보이면 위아래로 회피" : "북쪽 전투  ·  노란 원에 다이오드가 내려와요"
            }
            if session.state.north == 2 {
                if session.state.guide == Int32(EP_GUIDE_PAD) {
                    if hero.x > 913 { return "열쇠가 나타났어요  ·  왼쪽 원통 앞으로" }
                    if hero.x < 880 { return "원통 가운데로 살짝 →" }
                    return "원통 앞에서 ↑ + A"
                }
                return hero.x > 854 ? "← + A로 파란 발판에 점프" : "열쇠를 향해 위로 이동"
            }
            if session.state.upper != 0 { return upperHint }
            if session.state.mapIndex == 1 {
                if hero.x < 160 { return "MAP001  ·  발판 끝에서 → + A" }
                if session.state.remaining != 0 { return "디스크 가까이에서 X로 공격" }
                switch session.state.keyPhase {
                case 0: return "오른쪽으로 더 가면 열쇠가 나와요"
                case 1: return "왼쪽 아래의 파란 발판으로 돌아가세요"
                case 2: return "파란 발판 위의 열쇠를 주우세요"
                case 3:
                    if abs(hero.x - 475) > 14 { return "열쇠 획득  ·  화살표를 따라 리프트 앞으로" }
                    return "↑ + A로 은색 리프트에 올라가세요"
                default:
                    if hero.y >= 1104 || abs(hero.x - 475) > 28 { return "리프트 앞으로 이동한 뒤 ↑ + A" }
                    return session.state.liftHeight >= 364 ? "지금 ↑ + A로 윗단에 점프!" : "리프트가 올라가면 ↑ + A"
                }
            }
            if session.state.pcMotion != 0 {
                if hero.x >= 2664 && hero.y >= 1088 && session.state.eastOpen == 0 {
                    return "오른쪽으로 더 가면 계단이 열려요"
                }
                if session.state.hop == 2 { return "멀리뛰기" }
                if session.state.hop == 1 { return "짧은 도약  ·  다음엔 준비 완료 후 A" }
                if jumpReady {
                    return session.touchRun.held ? "멀리뛰기 준비 완료  ·  끝에서 A로 밀기" : "멀리뛰기 준비 완료  ·  끝에서 A"
                }
                if session.state.running != 0 { return "달리기 중  ·  발판 끝에서 A로 점프" }
                if hero.x >= 2664 && hero.y >= 1104 { return "화살표를 따라 계단 앞에서 ↑ + A" }
                if hero.x >= 2664 && hero.y >= 1088 { return "↑ + A로 다음 단 올라가기" }
                if hero.x >= 2270 && hero.x < 2664 {
                    return session.touchRun.held ? "→ 유지  ·  준비 완료가 뜨면 끝에서 A" : "→ 방향과 달리기를 꾹 누르세요"
                }
                if hero.x < 1288 { return "발판 끝에서 → + A  ·  달리기는 꾹 누르기" }
                if session.state.phase == 2 && hero.y >= 992 { return "가운데 높은 단을 밟고 ↑ + A" }
            }
            if hero.x >= 2664 && hero.y >= 1088 { return "위쪽으로 이동하며 A로 올라가기" }
            if session.state.phase == 2 && hero.y >= 992 { return "위쪽으로 이동하며 A로 한 번 더 점프" }
            if hero.x < 2664 && (session.state.phase == 3 || (hero.x < 1328 && hero.z == 0)) {
                return "발판 끝에서 오른쪽을 누른 채 A로 점프"
            }
            if session.state.phase == 0 { return "화살표를 따라 이동  ·  B 교체" }
        }
        switch session.state.phase {
        case 1: return "X 공격  ·  A 점프 회피"
        case 2: return "출구의 민트색 발판 위로 이동"
        default: return session.state.defeated == 0 ? "MAP000  ·  화살표를 따라 이동" : "빨간 축전기를 치면 체력 회복"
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
    @ViewBuilder
    private func actions(_ layout: PlayLayout) -> some View {
        if let pad = layout.diamond {
            let radius: CGFloat = pad.radiusFromCenter
            ZStack {
                action(.b, "교대", .pink, pad.diameter).offset(y: -radius)
                runButton(pad).offset(x: -radius)
                action(.x, attackLabel, .mint, pad.diameter).offset(x: radius)
                action(.a, jumpLabel, amber, pad.diameter).offset(y: radius)
            }
            .frame(width: pad.side, height: pad.side)
        } else {
            let size = layout.stick
            let d: CGFloat = max(44, size * 0.46)
            ZStack {
                action(.x, attackLabel, .mint, d, halo: 0).offset(x: -size*0.25)
                action(.a, jumpLabel, amber, d, halo: 0).offset(x: size*0.24, y: size*0.245)
                if session.game.players == 1 {
                    action(.b, "교대", .pink, d, halo: 0).offset(x: size*0.24, y: -size*0.245)
                }
            }.frame(width: size, height: size)
        }
    }

    private func runButton(_ pad: ActionDiamond) -> some View {
        let on = session.touchRun.held
        let d = pad.diameter
        return VStack(spacing: 1) {
            Image(systemName: "figure.run")
                .font(.system(size: d * 0.30, weight: .bold))
            Text("달리기").font(.system(size: d * 0.225, weight: .heavy))
        }
        .frame(width: d, height: d)
        .foregroundStyle(on ? Color.black : Color.white)
        .background(on ? Color(red: 0.58, green: 0.80, blue: 1) :
                        Color(red: 0.19, green: 0.32, blue: 0.68), in: Circle())
        .overlay(Circle().strokeBorder(on ? Color.white : Color.white.opacity(0.35),
                                       lineWidth: on ? 3 : 1))
        .scaleEffect(on ? 0.94 : 1)
        .frame(width: pad.target, height: pad.target)
        .contentShape(Circle())
        .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .local)
            .updating($runContact) { _, active, _ in active = true }
            .onChanged { value in session.dragRun(value.location, in: pad) }
            .onEnded { value in
                session.dragRun(value.location, in: pad)
                session.releaseRun()
            })
        .onChange(of: runContact) { active in
            if !active { session.releaseRun() }
        }
        .onDisappear { session.releaseRun() }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("달리기")
        .accessibilityAddTraits(.isButton)
        .accessibilityValue(Text(on ? "누르는 중" : "대기"))
        .accessibilityHint("누른 채 좌우로 이동하세요. 점프 버튼으로 밀면 뛰어오릅니다.")
    }

    private var jumpLabel: String {
        if !session.inStage { return "점프" }
        if session.state.dialogue != 0 { return "다음" }
        if (76...79).contains(session.state.crossing) && session.state.hasTerminal == 1 { return "내리기" }
        if session.state.crossing == 63 && session.state.hasDiskLift == 1 { return "내리기" }
        if session.state.routeJump != 0 {
            return session.state.candy == 1 ? "내리기" : "오르기"
        }
        return "점프"
    }
    private var attackLabel: String {
        if session.inStage && session.state.dialogue != 0 { return "대화" }
        if session.inStage && session.state.picking != 0 { return "줍는 중" }
        if session.inStage && (session.state.tradeAction == 6 || session.state.tradeAction == 7) { return "삽입" }
        if session.inStage && session.state.tradeAction == 3 { return "건네기" }
        if session.inStage && session.state.tradeAction != 0 { return "이동" }
        return session.inStage && session.state.pickupTarget != 0 ? "줍기" : "공격"
    }
    private func action(_ key: PadKey, _ label: String, _ color: Color,
                        _ diameter: CGFloat, halo: CGFloat = 4) -> some View {
        let pressed = session.buttons.contains(key)
        return VStack(spacing: 0) {
            Text(key.rawValue).font(.system(size: diameter*0.30, weight: .black, design: .rounded))
            Text(label).font(.system(size: diameter*0.24, weight: .heavy)).lineLimit(1).minimumScaleFactor(0.75)
        }
        .frame(width: diameter, height: diameter)
        .foregroundStyle(Color.black).background(pressed ? Color.white : color, in: Circle())
        .scaleEffect(pressed ? 0.94 : 1)
        .frame(width: diameter + halo, height: diameter + halo)
        .contentShape(Circle())
        .gesture(DragGesture(minimumDistance: 0).onChanged { _ in session.touch(key,true) }
            .onEnded { _ in session.touch(key,false) })
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text(label))
        .accessibilityAddTraits(.isButton)
        .accessibilityAction { session.touch(key, true); session.touch(key, false) }
    }

    private var resultTitle: String {
        if !session.inStage { return "연습 완료  ·  5 / 5" }
        if session.state.complete < 0 { return "다시 도전해 보세요" }
        if session.state.cliffPhase == 80 { return "MAPBOSS3  ·  기계실 보스 격파" }
        if session.state.cliffPhase == 76 { return "MAPBOSS3  ·  동굴 통과 및 기계실 도착" }
        if session.state.cliffPhase == 65 { return "MAP004  ·  동굴 입구 도착" }
        if session.state.cliffPhase == 57 { return "MAP004  ·  위층 바위 길 도착" }
        if session.state.cliffPhase == 41 { return "MAP004  ·  바위 광장 전투 완료" }
        if session.state.cliffPhase == 28 { return "MAP004  ·  파란 스위치 3개 작동 완료" }
        if session.state.mapIndex == 4 { return "MAP004  ·  바위 지대 전투 완료" }
        if session.state.rainPhase == 63 { return "MAP003  ·  동쪽 출구 도착" }
        if session.state.rainPhase == 50 { return "MAP003  ·  동쪽 계단 도착" }
        if session.state.rainPhase == 39 { return "MAP003  ·  디스크 열쇠 2개 획득" }
        if session.state.rainPhase == 27 { return "MAP003  ·  첫 디스크 열쇠 획득" }
        if session.state.rainPhase == 16 { return "MAP003  ·  위층 출입문 도착" }
        if session.state.rainPhase == 11 { return "MAP003  ·  위층 도착" }
        if session.state.mapIndex == 3 { return "MAP003  ·  보라색 컨베이어 도착" }
        if session.state.bossPhase == 7 { return "첫 보스  ·  하드디스크 격파" }
        if session.state.crossing == 98 { return "MAP002  ·  위층 출입구 도착" }
        if session.state.crossing == 76 { return "MAP002  ·  두 번째 디스크 열쇠 획득" }
        if session.state.crossing == 63 { return "MAP002  ·  디스크 열쇠 획득" }
        if session.state.crossing == 49 { return "MAP002  ·  동쪽 발판 도착" }
        if session.state.crossing == 19 { return "MAP002  ·  특수 열쇠 획득" }
        if session.state.crossing == 11 { return "MAP002  ·  아이와 첫 대화 완료" }
        if session.state.crossing == 8 { return "MAP002  ·  디스크 전투 완료" }
        if session.state.crossing == 5 { return "MAP002  ·  두 발판 전투 완료" }
        if session.state.mapIndex == 2 { return "MAP002  ·  첫 발판 도착" }
        if session.state.north == 5 { return "MAP001 통과  ·  HD 0.7.6을 연결하면 다음 맵으로 이어져요" }
        return session.state.mapIndex == 1 ? "MAP001  ·  북쪽 전투 구역 도착" : "MAP000  ·  출구 도착"
    }

    private var retryLabel: String {
        if session.state.cliffPhase >= 79 { return "기계실 전투부터 재도전" }
        if session.state.cliffPhase >= 77 { return "기계실 입장부터 재도전" }
        if session.state.cliffPhase >= 72 { return "세 번째 바위부터 재도전" }
        if session.state.cliffPhase >= 66 { return "동굴 안 첫 바위부터 재도전" }
        if session.state.cliffPhase >= 61 { return "동굴 앞 전투부터 재도전" }
        if session.state.cliffPhase >= 58 { return "동굴 앞 대화부터 재도전" }
        if session.state.cliffPhase >= 48 { return "위층 입구부터 재도전" }
        if session.state.cliffPhase >= 42 { return "광장 전투 직후부터 재도전" }
        if session.state.cliffPhase >= 34 { return "공중전화부터 재도전" }
        if session.state.cliffPhase >= 29 { return "스위치 작동 후부터 재도전" }
        if session.state.cliffPhase >= 27 { return "스위치 방부터 재도전" }
        if session.state.cliffPhase >= 13 { return "은색 발판 구간부터 재도전" }
        if session.state.mapIndex == 4 { return "바위 지대 입구부터 재도전" }
        if session.state.hasSummit == 1 && session.state.rainPhase >= 50 { return "동쪽 계단부터 재도전" }
        if session.state.hasRainEast == 1 && session.state.rainPhase >= 39 { return "동쪽 컨베이어부터 재도전" }
        if session.state.hasRainLower == 1 && session.state.rainPhase >= 27 { return "첫 열쇠 획득 후부터 재도전" }
        if session.state.hasRainKey == 1 && session.state.rainPhase >= 16 { return "출입문부터 재도전" }
        if session.state.hasRainGate == 1 && session.state.rainPhase >= 11 { return "위층 계단부터 재도전" }
        if session.state.rainPhase >= 6 { return "컨베이어부터 재도전" }
        if session.state.mapIndex == 3 { return "MAP003 입구부터 재도전" }
        if session.state.bossPhase > 0 { return "보스전 재도전" }
        if session.state.hasTerminal == 1 && session.state.crossing >= 76 {
            return session.state.crossing >= 90 ? "서쪽 단말기부터 재도전" : "두 번째 열쇠부터 재도전"
        }
        if session.state.hasDiskLift == 1 && session.state.crossing >= 63 {
            return session.state.crossing >= 67 ? "중앙 리프트부터 재도전" : "열쇠 발판부터 재도전"
        }
        if session.state.hasRamp == 1 && session.state.crossing >= 49 { return "컨베이어부터 재도전" }
        if session.state.hasEastRoute == 1 && (session.state.crossing == 19 || session.state.crossing >= 42) {
            return "동쪽 길부터 재도전"
        }
        if session.state.hasUpperRoute == 1 && session.state.crossing >= 30 {
            return session.state.crossing >= 36 ? "사탕 기둥부터 재도전" : "윗길부터 재도전"
        }
        if session.state.hasWestRoute == 1 && session.state.crossing >= 20 {
            return session.state.crossing >= 28 ? "무너지는 다리부터 재도전" : "서쪽 길부터 재도전"
        }
        if session.state.crossing >= 12 && session.state.hasTrade == 1 { return "사탕 기둥부터 재도전" }
        if session.state.crossing >= 8 && session.state.hasIsland == 1 { return "징검다리부터 재도전" }
        if session.state.crossing >= 5 && session.state.hasSaws == 1 { return "아이템부터 재도전" }
        if session.state.crossing >= 3 { return "두 번째 발판에서 재도전" }
        if session.state.crossing != 0 { return "MAP002 첫 전투 재도전" }
        if session.state.mapIndex == 2 || session.state.north >= 3 { return "열쇠 획득 후부터 재도전" }
        return session.state.north != 0 ? "북쪽 전투 재도전" : "리프트 위에서 재도전"
    }

    private var pausePanel: some View {
        let complete = session.page == .complete
        let blocked = session.game.players == 2 && session.padCount == 0
        return ZStack {
            Color.black.opacity(0.84).ignoresSafeArea()
            ScrollView {
                VStack(spacing: 15) {
                    Text(complete ? resultTitle : "일시 정지").font(.title2.bold())
                    if blocked { Text("게임패드를 다시 연결하세요.").foregroundStyle(amber) }
                    Button(complete ? (session.canRetryUpper ? retryLabel : "다시 시작") : "계속하기") {
                        if complete { session.restart() }
                        else { session.resume() }
                    }.disabled(blocked).buttonStyle(.borderedProminent).tint(.mint).foregroundStyle(.black)
                    if !complete && session.canRetryUpper {
                        Button(retryLabel) { session.restart() }
                            .font(.subheadline.bold()).foregroundStyle(amber)
                    }
                    if session.inStage {
                        Text(session.mapTitle + "  ·  " + (session.stage?.hd == true ? "HD" : (session.stage?.background == nil ? "대체 그래픽" : "개별 맵 이미지")) +
                             (session.state.bossPhase > 0 ? "  ·  FLOORBS1" : session.state.hasFloor == 0 ? "  ·  시험 지형" : "  ·  FLOOR\(session.state.mapIndex)"))
                            .font(.footnote).foregroundStyle(.secondary)
                    } else {
                        Toggle("구슬 자동 줍기", isOn: $session.autoPick)
                    }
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
