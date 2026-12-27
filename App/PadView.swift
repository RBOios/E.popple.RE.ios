import SwiftUI
import GameController
import Combine

enum PadKey: String, CaseIterable, Hashable {
    case up = "↑", left = "←", down = "↓", right = "→"
    case x = "X", y = "Y", a = "A", b = "B"
    case l1 = "L1", r1 = "R1", r2 = "R2", l3 = "L3"
    case start = "Start", select = "Select", r3 = "R3"

    var key: String {
        switch self {
        case .up: return "W"
        case .left: return "A"
        case .down: return "S"
        case .right: return "D"
        case .x: return "J"
        case .y: return "L"
        case .a: return "I"
        case .b: return "K"
        case .l1: return "1"
        case .r1: return "2"
        case .r2: return "3"
        case .l3: return "F11"
        case .start: return "Enter"
        case .select: return "Esc"
        case .r3: return "화면"
        }
    }

    static func pressed(on pad: GCExtendedGamepad) -> Set<PadKey> {
        var result = Set<PadKey>()
        let x = pad.dpad.xAxis.value == 0 ? pad.leftThumbstick.xAxis.value : pad.dpad.xAxis.value
        let y = pad.dpad.yAxis.value == 0 ? pad.leftThumbstick.yAxis.value : pad.dpad.yAxis.value
        if x < -0.45 { result.insert(.left) }
        if x > 0.45 { result.insert(.right) }
        if y > 0.45 { result.insert(.up) }
        if y < -0.45 { result.insert(.down) }
        if pad.buttonA.isPressed { result.insert(.a) }
        if pad.buttonB.isPressed { result.insert(.b) }
        if pad.buttonX.isPressed { result.insert(.x) }
        if pad.buttonY.isPressed { result.insert(.y) }
        if pad.leftShoulder.isPressed { result.insert(.l1) }
        if pad.rightShoulder.isPressed { result.insert(.r1) }
        if pad.rightTrigger.value > 0.5 { result.insert(.r2) }
        if pad.leftThumbstickButton?.isPressed == true { result.insert(.l3) }
        if pad.rightThumbstickButton?.isPressed == true { result.insert(.r3) }
        if pad.buttonMenu.isPressed { result.insert(.start) }
        if pad.buttonOptions?.isPressed == true { result.insert(.select) }
        return result
    }
}

struct PadView: View {
    @Environment(\.scenePhase) private var phase
    @AppStorage("fast43") private var fast = false
    @State private var touch = Set<PadKey>()
    @State private var gamepad = Set<PadKey>()
    @State private var heldSince: TimeInterval?
    @State private var device = "터치"
    private let ticks = Timer.publish(every: 1.0/60, on: .main, in: .common).autoconnect()
    private var keys: Set<PadKey> { touch.union(gamepad) }
    private var readout: String {
        let labels = PadKey.allCases.filter { keys.contains($0) }.map { $0.key }
        return labels.isEmpty ? "입력 대기" : labels.joined(separator: " + ")
    }

    var body: some View {
        ScrollView {
            VStack(spacing: 19) {
                HStack {
                    Label(device, systemImage: "gamecontroller")
                    Spacer()
                    Text(fast ? "960 × 720" : "1280 × 960").monospacedDigit()
                }.font(.footnote).foregroundStyle(Color.mint)
                Text(readout).font(.title2.bold().monospaced()).lineLimit(2).minimumScaleFactor(0.6)
                    .frame(maxWidth: .infinity, minHeight: 74)
                    .background(.mint.opacity(0.10), in: RoundedRectangle(cornerRadius: 16))
                    .accessibilityLabel("현재 입력 " + readout)
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(),spacing: 9), count: 4),spacing: 10) {
                    ForEach(PadKey.allCases, id: \.self) { key in
                        VStack(spacing: 6) {
                            Text(key.rawValue).font(.headline)
                            Text(key.key).font(.caption.monospaced())
                        }
                        .frame(maxWidth: .infinity, minHeight: 64)
                        .background(keys.contains(key) ? Color.mint : Color.white.opacity(0.10),
                                    in: RoundedRectangle(cornerRadius: 12))
                        .foregroundStyle(keys.contains(key) ? Color.black : Color.white)
                        .contentShape(Rectangle())
                        .gesture(DragGesture(minimumDistance: 0)
                            .onChanged { _ in touch.insert(key) }
                            .onEnded { _ in touch.remove(key) })
                        .accessibilityElement(children: .combine)
                    }
                }
                Text("버튼을 누르면 대응하는 키가 표시됩니다. R3를 1.2초 이상 눌렀다 떼면 4:3 해상도 설정이 바뀝니다. 이 설정은 기기에 저장됩니다.")
                    .font(.footnote).foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }.frame(maxWidth: 580).padding().frame(maxWidth: .infinity)
        }
        .navigationTitle("입력 테스트").navigationBarTitleDisplayMode(.inline)
        .onReceive(ticks) { _ in
            guard phase == .active else { return }
            let pad = GCController.controllers().compactMap { $0.extendedGamepad }.first
            let current = pad.map { PadKey.pressed(on: $0) } ?? []
            if current != gamepad { gamepad = current }
            let label = pad == nil ? "터치" : "게임패드 연결됨"
            if label != device { device = label }
        }
        .onChange(of: keys.contains(.r3)) { down in
            let now = ProcessInfo.processInfo.systemUptime
            if down {
                heldSince = now
            } else {
                if let start = heldSince, now - start >= 1.2 { fast.toggle() }
                heldSince = nil
            }
        }
        .onChange(of: phase) { newValue in
            if newValue != .active { heldSince = nil; touch.removeAll(); gamepad.removeAll() }
        }
    }
}
