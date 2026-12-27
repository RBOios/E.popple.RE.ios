# EP Port · iOS 0.1

EP Fan Remastered 1.2.7 APK에서 확인한 설치 절차와 입력 매핑을 iOS로 옮긴 첫 단계입니다. **이 버전에는 게임을 실행할 엔진이 없습니다.** 원본 PC판을 가져와도 플레이 화면이 열리지 않습니다.

| 기능 | 현재 범위 |
| --- | --- |
| 빌드 | iOS 16 이상, iPhone과 iPad용 arm64 미서명 IPA |
| 데이터 | 원본 ZIP 선택, 파일 260개 검증 및 저장, 재검증, 취소, 기기 복사본 삭제 |
| 입력 | 원본 없이 터치 및 확장 게임패드의 대응 키 확인 |
| 오디오 | 가져오기에 성공한 뒤 기본 음악 17개, 힙합 14개, 효과음 105개 중 WAV 선택 재생 |
| 플레이 | Windows 게임 코드 분석, 그래픽 및 게임 로직 이식 필요 |

## GitHub Actions에서 빌드하기

1. ZIP을 PC에 풉니다. 새 저장소 최상위에서 `.github`, `EPPort.xcodeproj`, `App`, `Core`, `Resources`, `Tests`, `Tools`가 바로 보여야 합니다. ZIP 파일 자체나 상위 폴더를 통째로 올리면 워크플로를 찾지 못합니다.
2. 프로젝트 파일만 새 저장소의 기본 브랜치에 커밋합니다. GitHub Desktop을 쓴다면 빈 저장소의 로컬 폴더에 숨김 파일까지 복사한 다음 Commit과 Push를 실행하면 됩니다. 게임 원본, APK, 인증서, 프로비저닝 프로파일은 필요 없습니다.
3. `main` 또는 `master`에 푸시하면 자동으로 시작합니다. 직접 실행할 때는 GitHub의 **Actions → Build unsigned IPA → Run workflow**를 선택합니다. 수동 실행은 기본 브랜치에 워크플로가 등록된 뒤 가능합니다.
4. 실행이 성공하면 하단 **Artifacts → EPPort-unsigned**를 내려받습니다. 내려받은 ZIP을 한 번 풀면 `EPPort-unsigned.ipa`가 들어 있습니다.
5. 본인이 사용하는 iOS 서명 도구로 IPA에 서명한 뒤 설치하세요. 서명 정보는 이 프로젝트에서 다루지 않습니다. 앱의 기본 번들 ID는 `local.ephd01.ios`입니다. 업데이트할 때 사용한 번들 ID와 서명 계정을 유지하세요.

워크플로는 `.github/workflows/ios.yml`에 있습니다. GitHub 호스팅 macOS 러너에서 작은 테스트용 ZIP을 생성하고 importer를 검사한 뒤, Xcode로 기기용 Release 빌드를 만듭니다. 마지막으로 IPA의 arm64 실행 파일, Info.plist, 설치 목록, 리소스와 서명 프로파일 유무를 검사합니다. 실제 기기에서의 구동은 별도 확인이 필요합니다.

## 앱에서 데이터 확인하기

- **입력 테스트**는 PC 파일 없이 바로 열립니다. 키 표시와 해상도 설정만 시험합니다.
- **원본 ZIP 선택**에서 PC판 `EPv1.0.2612211015.zip`을 선택하세요. 파일 앱에서 기기에 먼저 다운로드해 두세요. ZIP과 별도로 약 6GB의 여유 공간을 확보하고 작업이 끝날 때까지 앱을 열어 두세요.
- 원본 데이터 크기는 4,440,402,993바이트입니다. ZIP 루트에 `Play/`가 있거나 `EPv1.0.2612211015/` 아래에 파일이 있는 구성을 지원합니다. 암호가 없고 분할되지 않은 Store 또는 Deflate 방식의 ZIP과 ZIP64를 처리합니다.
- 가져올 때 APK의 `assets/epfiles.tsv`와 같은 목록으로 경로, 바이트 수 및 SHA-256을 확인합니다. 검증할 때는 원본 ZIP의 CRC도 확인합니다. 원본과 다른 설정 파일이나 음원도 거부합니다. 게임을 실행해 설정이 변경된 폴더보다 수정 전 원본 ZIP을 사용하세요.
- 목록에 있는 파일만 앱의 Application Support/EPPort/EP1221에 복사합니다. 외부로 보내거나 EXE를 실행하지 않습니다. 새 임시 폴더에서 전부 검증한 후 폴더를 이동합니다. 앱이 강제 종료되면 다음 시작 시 미완료 폴더를 정리합니다. 기기의 원본 ZIP은 보존합니다.
- 설치 데이터는 백업 대상에서 제외합니다. 앱을 지우거나 복사본을 삭제하면 다시 가져와야 합니다. 원본 ZIP을 따로 보관하세요.

### 입력 매핑

| 버튼 | 대응하는 PC 키 |
| --- | --- |
| ↑ / ← / ↓ / → 또는 왼쪽 스틱 | W / A / S / D |
| A / B / X / Y | I / K / J / L |
| L1 / R1 / R2 | 1 / 2 / 3 |
| L3 / Start / Select | F11 / Enter / Esc |
| R3를 1.2초 이상 누른 뒤 놓기 | 1280×960 및 960×720 설정 전환 |

앱의 입력 테스트는 연결된 첫 번째 확장 게임패드를 사용합니다. 실제 게임의 화면 해상도 변경, 배경음 루프 수정, 세이브 연동은 구현 전입니다.

## 플레이 기능을 이어서 개발하려면

APK의 `classes2.dex`에는 `local.ephd01.Boot`와 `GameZip`이 있습니다. 이 런처는 PC판 파일을 별도로 요구하고 Winlator, Wine, Box64 및 Wine Mono 환경을 준비합니다. `assets/epmono.zip`에는 런타임이 들어 있습니다. 앱에 포함한 TSV는 파일 이름과 크기, 해시만 담고 있습니다.

먼저 아래 파일을 원래 경로 그대로 모으면 실행 파일 형식과 의존성, 설정, 각 파일의 역할을 확인할 수 있습니다. 원본이 크면 별도로 제공한 PC용 HTML 도구를 로컬에서 열어 5개만 모을 수 있습니다. 이 소형 ZIP은 iOS 설치용으로 사용할 수 없습니다.

- `PoppleHD-Game.exe`
- `Play/Popple.exe`
- `Play/Remaster/tools/StagePreview.exe`
- `Play/Remaster/game-settings.ini`
- `읽어주세요.txt`

소스가 있다면 프로젝트와 빌드 설정을 우선 확인하세요. EXE만 있는 경우 관리 코드와 네이티브 코드의 구분, 그래픽 및 입력 API, PAK 로더, 스테이지 로직을 확인한 뒤 이식 범위를 판단해야 합니다. Windows EXE와 Android용 라이브러리를 IPA에 포함하는 것만으로 iOS에서 게임이 실행되지는 않습니다.

## 로컬 검사

Mac에서는 Xcode와 iOS SDK를 준비한 뒤 프로젝트 루트에서 실행합니다. 외부 패키지 관리자는 쓰지 않습니다.

```sh
python3 Tests/test_core.py
bash Tools/build-ipa.sh
```

Linux에서도 C++17 컴파일러와 zlib 및 OpenSSL 개발 헤더가 있으면 파일 처리 테스트를 실행할 수 있습니다. Apple 플랫폼에서는 CommonCrypto를 사용합니다. 대용량 검사는 원래와 같은 이름과 크기로 0을 채운 260개 파일과 테스트 전용 해시를 만들어 저장과 재검증을 시험합니다. 작업 폴더에 6GB 이상 여유가 필요합니다.

```sh
python3 Tests/test_large.py
```

실제 게임 파일, APK, Windows 실행 환경, 인증서 및 빌드된 IPA는 들어 있지 않습니다. 프로젝트 준비 단계에서 Linux의 합성 데이터 검사를 통과했습니다. 실제 PC판 ZIP, Xcode 빌드 및 iOS 실기기 동작은 확인 전입니다.

[GitHub 워크플로 수동 실행 안내](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/manually-run-a-workflow) · [GitHub Actions 산출물](https://github.com/actions/upload-artifact)
