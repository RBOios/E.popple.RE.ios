# PC판 분석과 검증 결과

## 실행 경로

제공된 PC판 샘플의 실행 파일 3개와 설명서는 APK 검증 목록 및 PC판 분할 ZIP에서 추출한 파일과 일치했다. 실행 파일을 구동하지 않고 PE 헤더, .NET 메타데이터와 메서드의 호출 관계를 확인했다.

| 구성 요소 | 확인한 동작 | iOS에 남은 작업 |
| --- | --- | --- |
| PoppleHD-Game.exe | x64 .NET 런처. PortableLauncher.Main이 StagePreview.exe를 찾아 --game 인수로 실행 | iOS의 앱 진입점과 파일 선택으로 대체 |
| Play/Remaster/tools/StagePreview.exe | x64 .NET 게임 본체. StagePreviewForm, NativeRestart, NativeRetailGame, NativeStageVm을 포함 | Windows 창과 분리된 게임 진행 및 상태 관리 필요 |
| Play/Popple.exe | DOS용 LE 실행 파일. NativeStageVm이 원본 검증 후 사용 | 원작 코드가 담당하는 동작 및 파일 접근 방식 파악 필요 |
| unicorn.dll | 2.1.4 배포 자료와 x86 에뮬레이터 호출 확인. 메모리, 레지스터, 입출력, 실행 및 정지 기능 사용 | iOS에서 지원할 CPU 실행 방식 또는 스테이지 로직의 네이티브 이식 필요 |
| WinForms, System.Drawing, GDI, Direct3D 11, Direct2D | 창, 그리기, 가속 렌더링 | 타이틀, 캐릭터, 배경, HUD 렌더러 이식 필요 |
| XInput, WinMM | 게임패드, PCM 오디오, 음악 출력 | 현재는 입력·오디오 단독 테스트만 구현 |
| AssetPack, NativeRestartArt | PAK 기반 화면과 원작 FLI 영상 처리 | 현재는 외부 파일로 제공된 원작 FLI만 재생. HD PAK 로더와 메뉴는 미구현 |

Android APK는 Winlator, Wine, Box64, Wine Mono를 준비한다. Windows 호스트와 x86 실행 계층을 모두 사용하므로 iOS 앱으로 패키징하는 단계만으로 스테이지가 실행되지는 않는다. 이번 빌드는 Windows 코드를 실행하거나 외부 실행 환경을 내려받지 않는다.

## PC판과 APK 기준판의 차이

PC판 259개 중 257개가 APK 목록과 경로·길이·SHA-256까지 일치했다. 두 PAK는 실제 PC판에서 읽은 해시로 별도 등록했다. PC판 설명서상 설정 파일은 실행하면서 만들어진다.

| 경로 | PC판 바이트 | APK 기준 바이트 |
| --- | ---: | ---: |
| Play/Remaster/packs/assets.pak | 293,740,650 | 293,713,474 |
| Play/Remaster/packs/images.pak | 3,243,551,702 | 3,246,460,010 |
| Play/Remaster/game-settings.ini | 배포본에 없음 | 1,165 |

## 검증한 범위

- Linux에서 C++17로 앱과 같은 ZIP 읽기 코드를 빌드했다. 제공된 분할 파일 9개를 읽고 259개 항목을 추출한 뒤 4,437,520,696바이트 전체를 다시 검증했다. 앱에 넣는 목록은 독립적인 Python 추출기로 구한 값이다.
- 영상용 ZIP의 다섯 파일도 추출과 재검증을 통과했다. 설치 목록은 게임 데이터의 판본을 구분하기 위한 것으로 외부 배포자의 신원을 증명하지 않는다.
- FLI의 6비트 팔레트, BRUN, LC, COPY와 반복 프레임을 처리한다. Scene.pop과 Popple.da6에서 COPY 항목이 64,004바이트로 기록되어 실제 프레임보다 2바이트 짧은 사례가 각각 56개와 169개 있었다. 마지막 항목에 정확히 64,000바이트가 남을 때만 보정한다. 원본 데이터에는 쓰지 않는다.
- 원본을 직접 읽은 C++ 출력과 비교용 사본의 해당 길이 필드만 보정한 뒤 FFmpeg로 출력한 RGBA를 프레임별로 대조했다. 아래 1,464프레임이 모두 일치했다. 다음 반복을 위한 마지막 프레임은 제외했다.

| 파일 | 프레임 | 원본 헤더 기준 재생 속도 | 내용 |
| --- | ---: | ---: | --- |
| Byte.pop | 90 | 17.5 fps | 로고 |
| Scene.pop | 855 | 14 fps | 오프닝 |
| Popple.da6 | 519 | 14 fps | 엔딩 |

**Xcode 빌드, 서명, iPhone과 iPad 실기기 구동, 컨트롤러 반응 및 오디오 동기화는 확인 전이다.** 제공하는 MP4는 C++ 디코더가 만든 프레임에 원본 음악을 입혀 4:3으로 인코딩한 미리보기다. 기기의 실행 화면을 녹화한 영상은 아니다.

## 다음 개발 목표

먼저 StagePreview의 원본 프로젝트가 있다면 NativeStageVm과 NativeRetailGame, AssetPack, 화면 코드 사이의 의존성을 분리한다. 목표는 원본 데이터로 한 스테이지를 초기화하고 같은 입력에 대해 같은 캐릭터 위치와 충돌 결과를 재현하는 것이다. 그다음 그래픽, 터치, 게임패드, 오디오와 세이브를 연결한다. 소스가 없으면 별도로 게임 동작을 복원해야 하며 실제 완성 가능성과 일정은 아직 확정할 수 없다.
