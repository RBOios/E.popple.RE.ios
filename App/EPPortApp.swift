import SwiftUI
import UniformTypeIdentifiers

@main
struct EPPortApp: App {
    @Environment(\.scenePhase) private var phase
    @StateObject private var install = Installation()

    init() {
        // Create the log before restoring the data folder, even on a first launch.
        _ = SessionLog.shared
    }

    var body: some Scene {
        WindowGroup {
            Dashboard(store: install)
                .preferredColorScheme(.dark)
                .tint(.mint)
        }
        .onChange(of: phase) { state in
            switch state {
            case .active: SessionLog.record("앱 활성화")
            case .background: SessionLog.record("백그라운드 진입")
            default: break
            }
        }
    }
}

struct Dashboard: View {
    @ObservedObject var store: Installation
    @State private var picking = false
    @State private var deleting = false
    private enum Selection { case dataFolder, splitZIP, zip, graphics, pak }
    @State private var selection: Selection = .dataFolder
    @State private var training = false
    @State private var zipExpanded = false

    private func choose(_ type: Selection) {
        selection = type
        picking = true
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 22) {
                    HStack {
                        Image(systemName: "square.stack.3d.up.fill")
                        Text("EP   /   iOS").tracking(2)
                        Spacer()
                        Text("PORT   \(SessionLog.version)").font(.caption.monospacedDigit())
                    }
                    .font(.subheadline.bold()).foregroundStyle(Color.mint)
                    VStack(alignment: .leading, spacing: 8) {
                        Text("Electronic Popple").font(.system(.largeTitle, design: .rounded).bold())
                        Text("PC 게임을 먼저 연결하고 스테이지 HD 그래픽에서 HD PAK 파일이나 HD 폴더를 선택하세요. HD 0.8.9에서는 MAP003의 보라색 컨베이어 두 개를 타고 위층까지 올라갈 수 있습니다. 타이틀의 최신 버튼으로 컨베이어 앞에서 시작하세요.")
                            .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                    if store.present && !store.busy && store.edition != .films {
                        Button { training = true } label: {
                            option("play.fill", "타이틀 화면", store.graphics == nil && store.bundledGraphics == nil
                                   ? "MAP000 기본 화면 · 1~2인 조작 연습" : "HD 플레이 · 1~2인 조작 연습")
                        }.background(Color.mint.opacity(0.14), in: RoundedRectangle(cornerRadius: 18))
                    }
                    if store.present && !store.busy && store.edition != .films { graphicsPanel }
                    importPanel
                    VStack(spacing: 0) {
                        if store.present && !store.busy {
                            NavigationLink {
                                FilmView(play: store.play)
                            } label: {
                                option("film.fill", "원작 영상", "로고 · 오프닝 · 엔딩")
                            }
                            Divider().padding(.leading, 54)
                        }
                        NavigationLink {
                            PadView()
                                .onAppear { SessionLog.record("입력 테스트 열기") }
                        } label: {
                            option("gamecontroller.fill", "입력 테스트", "터치 · 블루투스 게임패드")
                        }
                        Divider().padding(.leading, 54)
                        NavigationLink {
                            AudioView(play: store.play, filmsOnly: store.edition == .films)
                        } label: {
                            option("waveform", "사운드 테스트", store.present ? (store.edition == .films ? "오프닝 · 엔딩" : "기본 음악 · 힙합 · 효과음") : "데이터를 가져오면 열립니다")
                        }
                        .disabled(!store.present || store.busy)
                        .opacity(store.present && !store.busy ? 1 : 0.45)
                    }
                    .background(.white.opacity(0.055), in: RoundedRectangle(cornerRadius: 20))
                    logPanel
                    if store.hasCopy && !store.busy {
                        Button("앱 내부 복사본 삭제",role: .destructive) { deleting = true }
                            .font(.footnote).padding(.vertical, 8)
                    }
                }
                .frame(maxWidth: 580)
                .padding(22)
                .frame(maxWidth: .infinity)
            }
            .background(LinearGradient(colors: [Color(red:0.06,green:0.15,blue:0.18),Color(red:0.045,green:0.06,blue:0.10)],
                                       startPoint: .topLeading, endPoint: .bottomTrailing).ignoresSafeArea())
            .navigationBarTitleDisplayMode(.inline)
            .fullScreenCover(isPresented: $training) {
                PracticeView(play: store.play, graphics: store.graphics ?? store.bundledGraphics)
            }
            .fileImporter(isPresented: $picking, allowedContentTypes: selection == .pak ? [.data] : (selection == .zip ? [.zip] : [.folder])) { result in
                switch result {
                case .success(let url):
                    if selection == .graphics || selection == .pak {
                        store.connectGraphics(url, pak: selection == .pak)
                    }
                    else if selection == .dataFolder { store.connect(url) }
                    else { store.start(url) }
                case .failure(let error): store.showError(error)
                }
            }
            .confirmationDialog("앱에 복사한 데이터 \(store.copyEdition.space)를 삭제할까요?", isPresented: $deleting, titleVisibility: .visible) {
                Button("복사본 삭제", role: .destructive) { store.remove() }
                Button("취소", role: .cancel) {}
            } message: { Text("파일 앱의 데이터 폴더와 원본 ZIP은 그대로 남습니다.") }
        }
    }

    private var graphicsPanel: some View {
        VStack(alignment: .leading, spacing: 10) {
            Label("스테이지 HD 그래픽", systemImage: "photo.on.rectangle.angled").font(.headline)
            if let selected = store.graphics {
                Text(selected.url.lastPathComponent).font(.callout.monospaced())
                    .lineLimit(1).truncationMode(.middle)
            } else if let source = store.bundledGraphics {
                Text(source.url.lastPathComponent + " · 내장 HD 자료 사용 중").font(.footnote)
            }
            Text("EP Port용 .pak 파일 하나를 선택하세요. 압축을 풀 필요가 없습니다. 기존 HD 폴더도 사용할 수 있습니다.")
                .font(.footnote).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Button { choose(.pak) } label: {
                Label("HD PAK 선택", systemImage: "archivebox.fill")
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.vertical, 6)
            }.buttonStyle(.borderedProminent).tint(.mint).foregroundStyle(.black)
            HStack(spacing: 20) {
                Button(store.graphics == nil ? "HD 폴더 선택" : "HD 폴더 변경") { choose(.graphics) }
                if store.graphics != nil {
                    Button("HD 연결 해제") { store.unlinkGraphics() }
                }
            }.font(.subheadline.bold()).foregroundStyle(Color.mint)
        }
        .padding(18).frame(maxWidth: .infinity, alignment: .leading)
        .background(.white.opacity(0.055), in: RoundedRectangle(cornerRadius: 20))
    }

    @ViewBuilder private var logPanel: some View {
        if let url = SessionLog.shared?.url {
            VStack(alignment: .leading, spacing: 6) {
                ShareLink(item: url) {
                    Label("실행 로그 공유", systemImage: "square.and.arrow.up")
                        .font(.subheadline.bold()).padding(.vertical, 8)
                }
                Text("앱을 완전히 종료하고 다시 열면 EPPort.log를 덮어씁니다.")
                    .font(.footnote).foregroundStyle(.secondary)
            }
        } else {
            Text("실행 로그를 만들지 못했습니다. 기기의 저장 공간을 확인하세요.")
                .font(.footnote).foregroundStyle(.orange)
        }
    }

    private var importPanel: some View {
        VStack(alignment: .leading, spacing: 16) {
            Label(store.linked ? "데이터 폴더 연결됨" : (store.hasCopy ? "앱 내부 복사본 사용 중" : "데이터 가져오기"),
                  systemImage: store.linked ? "folder.fill" : (store.hasCopy ? "externaldrive.fill" : "archivebox.fill"))
                .font(.headline)
            if !store.busy && !store.present {
                Picker("데이터 종류", selection: $store.edition) {
                    ForEach(Edition.allCases) { edition in
                        Text(edition.label).tag(edition)
                    }
                }
                .pickerStyle(.segmented)
                .onChange(of: store.edition) { _ in store.message = "" }
            }
            if store.linked {
                Text(store.folderName).font(.callout.monospaced()).lineLimit(1).truncationMode(.middle)
                Text("\(store.edition.label) · 원본 폴더에서 직접 읽기")
                    .font(.footnote).foregroundStyle(.secondary)
                if store.hasCopy {
                    Text("기존 앱 내부 복사본도 보관 중입니다. 연결을 해제하면 복사본으로 돌아갑니다.")
                        .font(.footnote).foregroundStyle(.secondary)
                }
            } else if store.hasCopy {
                Text(store.edition.name).font(.callout.monospaced()).minimumScaleFactor(0.75).lineLimit(1)
                HStack {
                    Text("\(store.edition.count)개 파일")
                    Spacer()
                    Text(store.edition.space)
                }.font(.subheadline).foregroundStyle(.secondary)
            }
            if store.checkingGraphics {
                ProgressView("HD 자료 확인 중…")
            } else if store.busy {
                ProgressView(value: store.progress)
                HStack {
                    Text(store.item).lineLimit(1).truncationMode(.middle)
                    Spacer()
                    Text(store.progress, format: .percent.precision(.fractionLength(1)))
                }.font(.footnote.monospacedDigit())
                Text("작업이 끝날 때까지 앱을 열어 두세요.").font(.footnote)
                Button(store.cancelling ? "취소 중…" : "취소") { store.cancel() }.disabled(store.cancelling)
            } else {
                if !store.present {
                    Text(store.edition.instructions + " 앱에 복사하지 않고 폴더에서 읽습니다.")
                        .foregroundStyle(.secondary).font(.footnote)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Button { choose(.dataFolder) } label: {
                    Label(store.linked ? "데이터 폴더 변경" : "데이터 폴더 선택", systemImage: "folder.fill")
                        .font(.headline).frame(maxWidth: .infinity).padding(.vertical, 6)
                }.buttonStyle(.borderedProminent).foregroundStyle(Color.black)
                if store.present {
                    HStack(spacing: 20) {
                        Button { store.start(nil) } label: {
                            Label("다시 검증", systemImage: "checkmark.shield")
                        }
                        if store.linked {
                            Spacer()
                            Button("폴더 연결 해제") { store.disconnect() }
                        }
                    }.font(.subheadline)
                } else {
                    DisclosureGroup("ZIP에서 앱으로 복사", isExpanded: $zipExpanded) {
                        VStack(alignment: .leading, spacing: 14) {
                            Text("압축 파일 외에 " + (store.edition == .films ? "약 200MB" : "약 6GB") + "의 기기 여유 공간이 필요합니다.")
                                .font(.footnote).foregroundStyle(.secondary)
                            if store.edition == .pc {
                                Button("분할 ZIP 폴더 선택 (.z01~.z08 + .zip)") { choose(.splitZIP) }
                            }
                            Button("단일 ZIP 선택") { choose(.zip) }
                        }.padding(.top, 8).frame(maxWidth: .infinity, alignment: .leading)
                    }.font(.subheadline)
                }
            }
            if !store.message.isEmpty {
                Text(store.message).font(.footnote).foregroundStyle(store.failed ? Color.orange : Color.mint)
                    .fixedSize(horizontal: false, vertical: true).textSelection(.enabled)
            }
        }.padding(20).background(.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 20))
    }

    private func option(_ symbol: String, _ title: String, _ note: String) -> some View {
        HStack(spacing: 14) {
            Image(systemName: symbol).font(.title2).frame(width: 30)
            VStack(alignment: .leading, spacing: 4) {
                Text(title).font(.headline).foregroundStyle(.white)
                Text(note).font(.footnote).foregroundStyle(Color.white.opacity(0.65))
            }
            Spacer()
            Image(systemName: "chevron.right").font(.footnote)
        }.padding(16).contentShape(Rectangle())
    }
}
