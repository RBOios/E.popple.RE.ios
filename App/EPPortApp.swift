import SwiftUI
import UniformTypeIdentifiers

@main
struct EPPortApp: App {
    @StateObject private var install = Installation()
    var body: some Scene {
        WindowGroup {
            Dashboard(store: install)
                .preferredColorScheme(.dark)
                .tint(.mint)
        }
    }
}

struct Dashboard: View {
    @ObservedObject var store: Installation
    @State private var picking = false
    @State private var deleting = false
    @State private var folderSelection = false

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 22) {
                    HStack {
                        Image(systemName: "square.stack.3d.up.fill")
                        Text("EP   /   iOS").tracking(2)
                        Spacer()
                        Text("PORT   0.2").font(.caption.monospacedDigit())
                    }
                    .font(.subheadline.bold()).foregroundStyle(Color.mint)
                    VStack(alignment: .leading, spacing: 8) {
                        Text("Electronic Popple").font(.system(.largeTitle, design: .rounded).bold())
                        Text("원작 영상과 음악을 재생하고 조작을 확인할 수 있습니다. 스테이지 플레이는 아직 지원하지 않습니다.")
                            .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                    importPanel
                    VStack(spacing: 0) {
                        if store.present && !store.busy {
                            NavigationLink {
                                FilmView(base: store.directory)
                            } label: {
                                option("film.fill", "원작 영상", "로고 · 오프닝 · 엔딩")
                            }
                            Divider().padding(.leading, 54)
                        }
                        NavigationLink {
                            PadView()
                        } label: {
                            option("gamecontroller.fill", "입력 테스트", "터치 · 블루투스 게임패드")
                        }
                        Divider().padding(.leading, 54)
                        NavigationLink {
                            AudioView(base: store.directory, filmsOnly: store.edition == .films)
                        } label: {
                            option("waveform", "사운드 테스트", store.present ? (store.edition == .films ? "오프닝 · 엔딩" : "기본 음악 · 힙합 · 효과음") : "데이터를 가져오면 열립니다")
                        }
                        .disabled(!store.present || store.busy)
                        .opacity(store.present && !store.busy ? 1 : 0.45)
                    }
                    .background(.white.opacity(0.055), in: RoundedRectangle(cornerRadius: 20))
                    if store.present && !store.busy {
                        Button("기기에서 데이터 삭제",role: .destructive) { deleting = true }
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
            .fileImporter(isPresented: $picking, allowedContentTypes: folderSelection ? [.folder] : [.zip]) { result in
                switch result {
                case .success(let url): store.start(url)
                case .failure(let error): store.showError(error)
                }
            }
            .confirmationDialog("앱에 복사한 데이터 \(store.edition.space)를 삭제할까요?", isPresented: $deleting, titleVisibility: .visible) {
                Button("복사본 삭제", role: .destructive) { store.remove() }
                Button("취소", role: .cancel) {}
            } message: { Text("파일 앱에서 선택한 원본 ZIP은 그대로 남습니다.") }
        }
    }

    private var importPanel: some View {
        VStack(alignment: .leading, spacing: 16) {
            Label(store.present ? "데이터 보관 중" : "데이터 가져오기",
                  systemImage: store.present ? "externaldrive.fill" : "archivebox.fill")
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
            Text(store.edition.name).font(.callout.monospaced()).minimumScaleFactor(0.75).lineLimit(1)
            HStack {
                Text("\(store.edition.count)개 파일")
                Spacer()
                Text(store.edition.space)
            }.font(.subheadline).foregroundStyle(.secondary)
            if store.busy {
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
                    Text(store.edition.instructions)
                        .foregroundStyle(.secondary).font(.footnote)
                }
                Button {
                    if store.present { store.start(nil) }
                    else {
                        folderSelection = store.edition == .pc
                        picking = true
                    }
                } label: {
                    Label(store.present ? "다시 검증" : (store.edition == .pc ? "분할 ZIP 폴더 선택" : "ZIP 선택"), systemImage: store.present ? "checkmark.shield" : "folder")
                        .font(.headline).frame(maxWidth: .infinity).padding(.vertical, 6)
                }.buttonStyle(.borderedProminent).foregroundStyle(Color.black)
            }
            if !store.present && !store.busy && store.edition == .pc {
                Button("하나로 압축된 PC판 ZIP 선택") {
                    folderSelection = false
                    picking = true
                }.font(.footnote)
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
