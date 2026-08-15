# Low Latency Capture Viewer 모듈 분리 설계

## 1. 목적

현재 약 7,100줄의 `src/main.cpp`에 함께 들어 있는 캡처, 영상, 오디오,
설정, 창 관리, 진단 코드를 역할별 폴더와 파일로 분리한다.

이 작업의 최우선 목표는 코드 자체를 예쁘게 만드는 것이 아니다. 프로젝트의 핵심
목표인 **캡처보드의 최신 화면을 가장 단순한 경로로, 가능한 한 낮은 지연으로
표시하는 동작을 보존하는 것**이다. 모듈 분리는 이후 기능을 안전하게 추가하고
검증하기 위한 수단이다.

## 2. 절대 보존 조건

- 영상 콜백은 새 샘플을 최신 샘플 슬롯에 넣고 즉시 반환한다.
- 애플리케이션 영상 프레임 큐를 새로 만들지 않는다. 렌더링하지 못한 이전 프레임은
  계속 새 프레임으로 교체한다.
- NV12/YUY2 원시 입력은 현재의 직접 D3D11 Video Processor 경로를 유지한다.
- 프레임마다 새 메모리를 할당하거나 불필요한 전체 프레임 복사를 추가하지 않는다.
- GPU 업로드용 순환 텍스처는 프레임 큐가 아니며 현재 목적과 개수를 유지한다.
- 캡처 콜백에서 디코딩, 렌더링, 파일 기록 또는 UI 작업을 수행하지 않는다.
- 오디오 콜백은 전달된 PCM을 ring buffer에 짧게 복사하고 차단 없이 반환한다.
- 드리프트 보정이 꺼져 있으면 리샘플러를 완전히 우회한다.
- 진단, 로깅, UI 갱신은 캡처와 Present의 정상 경로를 차단하지 않는다.
- 파일 분리 전후의 기본 설정과 사용자 동작은 동일해야 한다.

## 3. 선택한 접근

기능별 모듈 분리와 명시적인 인터페이스를 사용한다. 완전한 프레임워크 재작성이나
범용 이벤트 버스는 도입하지 않는다. 실시간 경로에서는 가상 호출, 메시지 중계,
동적 객체 그래프 같은 불필요한 추상화를 피하고 구체적인 객체를 직접 호출한다.

전역 상태는 용도에 따라 `AppContext`, `RuntimeStats`, 개별 하위 시스템 객체로
옮긴다. 모든 상태를 하나의 거대한 서비스 컨테이너로 만들지는 않는다.

## 4. 목표 디렉터리

```text
src/
├─ app/
│  ├─ Application.h/.cpp
│  ├─ AppContext.h
│  └─ AppTypes.h
├─ capture/
│  ├─ DirectShowTypes.h
│  ├─ DeviceEnumerator.h/.cpp
│  ├─ DirectShowHelpers.h/.cpp
│  ├─ CaptureGraph.h/.cpp
│  ├─ VideoCaptureCallback.h/.cpp
│  └─ AudioCaptureCallback.h/.cpp
├─ video/
│  ├─ VideoFormats.h/.cpp
│  ├─ LatestVideoFrame.h/.cpp
│  ├─ CompressedDecoder.h/.cpp
│  └─ D3D11Renderer.h/.cpp
├─ audio/
│  ├─ PcmRingBuffer.h/.cpp
│  ├─ DriftResampler.h/.cpp
│  ├─ AudioEndpointEnumerator.h/.cpp
│  ├─ DefaultEndpointWatcher.h/.cpp
│  └─ WasapiRenderer.h/.cpp
├─ config/
│  ├─ AppSettings.h
│  ├─ SettingsStore.h/.cpp
│  └─ AppPaths.h/.cpp
├─ diagnostics/
│  ├─ RuntimeStats.h/.cpp
│  ├─ Logger.h/.cpp
│  └─ OsdTextBuilder.h/.cpp
├─ ui/
│  ├─ UiStrings.h
│  ├─ SettingsWindow.h/.cpp
│  ├─ ViewerWindow.h/.cpp
│  └─ WindowSizing.h/.cpp
├─ common/
│  ├─ ComPtrUtils.h
│  └─ ErrorUtils.h/.cpp
├─ main.cpp
└─ app.rc
```

## 5. 구성 요소의 책임

### app

`Application`은 설정 창, 캡처 그래프, 오디오 출력, 렌더러의 시작과 종료 순서만
조정한다. `AppContext`는 함께 사용해야 하는 설정과 실행 상태를 보관한다.
`main.cpp`에는 `Application::Run()`을 호출하는 진입점만 남긴다.

### capture

`DeviceEnumerator`는 DirectShow 영상 및 오디오 장치를 찾는다.
`DirectShowHelpers`는 필터, 핀, 미디어 타입을 다루는 작은 도구를 제공한다.
`CaptureGraph`는 한 개의 DirectShow 그래프를 구성하고 실행한다.
`VideoCaptureCallback`과 `AudioCaptureCallback`은 데이터를 전달만 하며 처리 작업을
수행하지 않는다.

### video

`VideoFormats`는 장치 지원 모드를 조사하고 선택한다. `LatestVideoFrame`은 큐가
아닌 단일 최신 샘플 교환 지점이다. `CompressedDecoder`는 사용자가 명시적으로
선택한 압축 입력만 Media Foundation으로 NV12 디코딩한다. `D3D11Renderer`는
업로드, VideoProcessorBlt, OSD 합성, Present와 그래픽 장치 복구를 담당한다.

### audio

`PcmRingBuffer`는 캡처와 재생 사이의 고정 용량 안전 버퍼이다.
`DriftResampler`는 설정이 켜졌을 때만 소비 속도를 미세 조정한다.
`AudioEndpointEnumerator`와 `DefaultEndpointWatcher`는 출력 장치 선택과 변경을
담당한다. `WasapiRenderer`는 Shared/Exclusive 출력 스레드를 소유한다.

### config

`AppSettings`는 설정 데이터 형식을 정의한다. `SettingsStore`는 INI 읽기, 쓰기,
기존 설정 이전을 담당한다. `AppPaths`는 실행 파일 및 사용자 데이터 경로를
계산한다.

### diagnostics

`RuntimeStats`는 atomic 기반 실시간 통계를 보관한다. `Logger`는 콘솔과 선택적
파일 로그를 담당한다. `OsdTextBuilder`는 통계를 표시 문자열로 변환한다. 통계
수집은 대기나 잠금을 정상 프레임 경로에 추가하지 않아야 한다.

### ui

`SettingsWindow`는 설정 선택과 사전 검사 결과 표시를 담당한다. `ViewerWindow`는
Win32 메시지, 전체화면, 입력을 처리한다. `WindowSizing`은 DPI, 화면 비율, 위치,
스냅 계산만 담당한다. UI는 캡처나 WASAPI 구현을 직접 소유하지 않는다.

### common

COM 자원 해제와 HRESULT 문자열 변환처럼 작고 상태가 없는 공통 코드만 둔다.
여기에 업무 로직을 모으지 않는다.

## 6. 데이터 흐름

### 원시 영상

```text
DirectShow video pin
  -> VideoCaptureCallback
  -> LatestVideoFrame (항상 1개, 이전 프레임 교체)
  -> D3D11Renderer upload ring
  -> D3D11 Video Processor
  -> OSD/HUD
  -> Present
```

### 압축 영상

```text
DirectShow compressed pin
  -> VideoCaptureCallback
  -> LatestVideoFrame (항상 1개)
  -> CompressedDecoder
  -> NV12 frame
  -> 기존 D3D11Renderer 경로
```

### 오디오

```text
DirectShow PCM pin
  -> AudioCaptureCallback
  -> PcmRingBuffer
  -> 선택적 DriftResampler
  -> 볼륨 ramp
  -> WASAPI Shared/Exclusive
```

## 7. 오류 처리

- 초기 캡처 그래프 구성 실패는 HRESULT와 실패 단계를 기록하고 설정 창으로 돌아간다.
- D3D11 장치 오류는 캡처 그래프와 오디오를 유지한 채 렌더러만 제한 횟수 복구한다.
- 기본 오디오 출력 변경은 `WasapiRenderer`만 재시작한다.
- 압축 디코더 오류는 압축 호환 모드 실패로 명확히 보고하며 원시 경로에 영향을
  주지 않는다.
- 종료는 콜백 중단, 그래프 정지, 스레드 종료, GPU/COM 자원 해제 순서를 명시한다.

## 8. 구현 및 검증 전략

분리는 다음 순서로 진행하며 각 단계가 끝날 때 Release x64 빌드를 확인한다.

1. 공통 타입과 설정 데이터
2. 경로, 설정 저장, 로그
3. 장치 열거와 DirectShow 보조 함수
4. PCM ring buffer와 drift resampler
5. WASAPI 출력
6. 최신 영상 슬롯과 압축 디코더
7. D3D11 렌더러
8. 창 크기 계산
9. 설정 창과 뷰어 창
10. CaptureGraph와 Application 조정 계층
11. 남은 전역 상태 정리

하드웨어 smoke test에서는 최소한 다음을 비교한다.

- 실제 협상된 해상도, 픽셀 포맷, FPS
- 10초 이상 캡처 및 Present 프레임 수
- stale/replaced 프레임 동작
- callback-to-Present 앱 처리 시간
- PCM 큐 깊이와 WASAPI padding
- 오디오 underrun/overrun
- Shared/Exclusive와 drift correction on/off
- F2 재설정, F11 전체화면, Tab OSD, 장치 초기화 실패 복귀

리팩터링 전 기준 수치를 먼저 기록하고, 동일 장비와 설정에서 분리 후 수치가
유의미하게 악화되면 구조 변경을 완료로 간주하지 않는다. 측정 노이즈를 고려해
여러 번 실행하며, 프레임 큐나 추가 버퍼로 수치를 숨기지 않는다.

## 9. 이번 범위에서 제외

- 새 사용자 기능 추가
- DirectShow를 다른 캡처 API로 교체
- 완전한 zero-copy 구현
- 자동 장치 재연결 추가
- 영상 녹화, 방송, 인코딩 기능
- UI 디자인 전면 개편
- 범용 플러그인 또는 이벤트 버스 도입

새 기능은 이 분리와 기준 검증이 끝난 다음 별도의 설계로 추가한다.
