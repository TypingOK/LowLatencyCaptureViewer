# Audio Phase 1 Review Remediation Design

## 1. 목적과 적용 범위

이 문서는 `f9fe9af..0df31b5`의 오디오 전용 모드 1차 구현에 대한 독립 코드 리뷰 결과를 반영한다. 기존 `2026-08-15-audio-only-monitor-design.md`의 기능 목표는 유지하며, Tasks 1~6이 다음 단계의 UI 및 애플리케이션 조립 전에 실제로 사용할 수 있는 기반이 되도록 수정한다.

이번 보완 범위는 다음과 같다.

- 믹서 DSP를 실제 WASAPI 출력 경로에 연결하고 클리핑 통계를 제공한다.
- 지연 통계를 실제 런타임에 연결하고 스레드 간 데이터 레이스를 제거한다.
- 로그의 2 MB 회전, 5개, 7일, 약 10 MB 제한과 사용자 파일 보호를 완성한다.
- 스펙트럼 분석을 고정 크기 FFT로 교체하고 손실형 진단 경계를 강화한다.
- PCM DirectShow 브랜치를 공통화하고 오디오 전용 그래프의 COM 수명을 수정한다.
- 리뷰에서 누락이 드러난 테스트를 실제 계약 중심으로 확장한다.

설정 화면, 믹서 창, 도움말, 단일 실행 파일의 최종 모드 분기는 후속 Tasks 7~9 범위다. 다만 그 단계에서 바로 연결할 수 있도록 모든 런타임 인터페이스와 소유권은 이번 보완에서 완성한다.

## 2. 절대 성능 불변 조건

이 프로젝트의 우선순위는 최소 오디오 지연이며 다음 조건은 기능보다 우선한다.

- 재생용 `PcmRingBuffer`는 애플리케이션 전체에 하나만 존재한다.
- DirectShow 콜백에서 대기, 파일 I/O, FFT, 동적 메모리 할당과 새로운 mutex 획득을 금지한다.
- WASAPI 정상 렌더 루프에서 파일 I/O, FFT, 동적 메모리 할당과 새로운 mutex 획득을 금지한다.
- 믹싱을 위해 두 번째 큐나 전체 PCM 패킷 복사본을 만들지 않는다.
- 기존 `PcmRingBuffer::Pop` 또는 `DriftResampler::Render`가 채우는 고정 `temp` 버퍼에서만 믹싱한다.
- 기본 믹서 상태에서는 프레임별 믹싱 루프를 건너뛰는 빠른 분기를 둔다.
- 진단 데이터가 불완전하거나 소비자가 늦으면 진단 결과를 폐기하고 재생을 계속한다.
- WASAPI 버퍼 크기, 이벤트 기반 깨우기, PCM 목표량과 드리프트 보정 정책을 변경하지 않는다.
- 영상 모드의 업로드, `VideoProcessorBlt`, `Present` 경로를 변경하지 않는다.

## 3. 실시간 믹서 통합

### 3.1 소유권과 설정 전달

`ApplicationState`가 `AudioMixControls`와 `std::atomic<uint64_t> audioClippedFrames`를 소유한다. 두 객체는 DirectShow 및 WASAPI 스레드보다 먼저 생성되고 두 스레드가 종료된 후 파괴된다.

`AudioRuntimeContext`는 포인터가 아닌 필수 참조로 두 객체를 받는다.

```cpp
struct AudioRuntimeContext {
    // 기존 필드
    AudioMixControls& mixControls;
    std::atomic<uint64_t>& clippedFrames;
    AudioLatencyStats& latencyStats;
};
```

`Application`은 저장된 전체·좌·우 볼륨, 채널 모드와 음소거를 `AudioMixControls`에 설정한 뒤 `WasapiRenderer`를 시작한다. 이후 UI 변경은 원자 필드만 갱신하며 그래프나 출력 장치를 재시작하지 않는다.

### 3.2 믹싱 위치

믹싱은 WASAPI 렌더 스레드가 기존 `temp` 버퍼를 채운 직후, `memcpy(out, temp.data(), ...)` 직전에 수행한다. 이 위치를 선택하는 이유는 다음과 같다.

- DirectShow 콜백의 작업량을 증가시키지 않는다.
- 링에는 원본 PCM이 한 번만 저장된다.
- 일반 Pop과 DriftResampler 출력에 동일한 설정이 적용된다.
- 기존 WASAPI 출력용 `temp`를 재사용하므로 추가 전체 복사가 없다.

렌더 깨우기마다 설정 스냅샷을 한 번만 읽는다. 다음 기본 상태에서는 기존 전체 볼륨 램프만 유지하고 새 프레임별 채널 믹싱을 건너뛴다.

```text
left=100, right=100, Stereo, muted=false
```

전체 볼륨은 기존 클릭 방지 램프 동작을 보존한다. 좌우 게인과 채널 매핑은 해당 패킷의 고정 스냅샷을 사용한다. 포화 전 값이 `INT16_MIN..INT16_MAX`를 벗어난 프레임은 한 번만 클리핑으로 집계한다.

```cpp
struct AudioMixFrameResult {
    int16_t left;
    int16_t right;
    bool clipped;
};

AudioMixFrameResult MixStereoFrame(
    int16_t left,
    int16_t right,
    const AudioMixSnapshot& controls,
    double masterGain);
```

이 함수는 순수 함수이며 할당, 잠금, 전역 상태 접근을 하지 않는다.

## 4. 지연 통계와 동시성

### 4.1 단일 작성자 원칙

`AudioLatencyStats`의 내부 누적 상태는 WASAPI 렌더 스레드만 수정한다. UI는 내부 버킷을 직접 읽지 않고 원자적으로 발행된 `AudioLatencySnapshot`만 읽는다.

UI의 초기화 버튼은 `RequestReset(nowMs, warmupMs)`로 원자 요청 값을 기록한다. 렌더 스레드는 다음 정상 깨우기에서 요청을 가져와 내부 상태를 초기화한다. 따라서 `Observe`와 초기화 사이에 mutex나 데이터 레이스가 없다.

```cpp
class AudioLatencyStats {
public:
    void RequestReset(uint64_t nowMs, uint64_t warmupMs) noexcept;
    void Observe(uint32_t ringFrames, uint32_t resamplerFrames,
                 uint32_t wasapiPaddingFrames, uint64_t nowMs) noexcept;
    AudioLatencySnapshot Snapshot() const noexcept;
};
```

스냅샷은 각 필드를 원자 변수로 보관하며 `Observe`가 한 표본을 처리한 뒤 release 저장한다. UI 값이 순간적으로 서로 다른 인접 표본에서 읽힐 수는 있지만 모든 값은 유효한 진단값이고 재생에 영향을 주지 않는다. 완전히 일관된 화면이 필요한 경우에만 generation을 앞뒤로 읽고 다르면 해당 UI 갱신을 건너뛴다.

### 4.2 런타임 연결과 초기화

`AudioRuntimeContext`는 `AudioLatencyStats&`를 필수로 받으며 nullable 상태를 허용하지 않는다. `WasapiRenderer`는 다음 시점에 2초 warmup 초기화를 요청 또는 직접 적용한다.

- 렌더 스레드 시작 후 WASAPI 클라이언트가 성공적으로 시작된 직후
- 기본 또는 지정 출력 장치가 성공적으로 다시 열린 직후

정상 렌더 깨우기마다 padding을 얻은 뒤 링·리샘플러·padding 프레임을 고정 정수 연산으로 관찰한다. 문자열 생성이나 로그 호출은 하지 않는다.

## 5. 로그 보관과 회전

### 5.1 정확한 대상 파일 판별

정리 대상은 다음 문법과 정확히 일치하는 일반 파일뿐이다.

```text
LowLatencyCapture_YYYYMMDD_HHMMSS.log
LowLatencyCapture_YYYYMMDD_HHMMSS_partNN.log
```

연·월·일·시·분·초와 part 번호는 모두 숫자여야 한다. 접두사만 같은 `LowLatencyCapture_notes.log`, `smoke-test.log`, 하위 디렉터리와 심볼릭 링크는 정리 대상이 아니다.

### 5.2 제한 정책

```cpp
struct LoggerLimits {
    uint64_t maxPartBytes = 2ull * 1024 * 1024;
    size_t maxFiles = 5;
    uint64_t maxTotalBytes = 10ull * 1024 * 1024;
    std::chrono::hours maxAge = std::chrono::hours(24 * 7);
};
```

`Logger::Open(true)`는 새 세션 파일을 열기 전에 대상 파일을 검색한다. 먼저 7일을 넘은 파일을 삭제하고, 남은 파일을 마지막 수정 시각과 파일명으로 안정 정렬한 뒤 최대 개수와 전체 크기를 만족할 때까지 가장 오래된 파일부터 삭제한다.

쓰기 전 UTF-8 출력 크기를 고정된 스택 버퍼 또는 길이 계산으로 확인한다. 현재 part가 비어 있지 않고 다음 한 줄로 2 MB를 넘는다면 먼저 다음 part로 회전한다. 단일 로그 메시지 자체가 2 MB보다 크면 해당 메시지를 저장 로그에서 생략하고 stderr 출력만 유지한다. 로그 실패는 `savedLogFile_`만 닫고 캡처와 재생을 계속한다.

파일 개수는 현재 열린 part를 포함하여 최대 5개다. 새 part 생성 직후에도 동일한 정리 함수를 호출한다. 5개 × 2 MB 제한이 전체 10 MB 상한과 일치하지만 두 제한을 별도 검사하여 사용자 지정 테스트 제한에서도 계약이 유지되게 한다.

## 6. 스펙트럼 진단

### 6.1 콜백 측 샘플 탭

`SpectrumSampleTap`은 재생 PCM과 독립된 고정 크기 원자 샘플 배열이다. DirectShow 콜백은 활성 상태에서만 L/R 평균 모노 샘플을 4프레임마다 하나 기록한다. decimation phase는 콜백 사이에 유지하여 패킷 길이에 따른 샘플 간격 변동을 방지한다.

생산자는 샘플을 저장한 후 write sequence를 release 저장한다. 소비자는 읽기 전후 sequence를 확인한다. 읽는 동안 생산자가 소비 구간을 덮어썼다면 `TakeLatest`는 0을 반환하여 그 화면 갱신을 폐기한다. 재시도하거나 생산자를 기다리지 않는다.

### 6.2 고정 FFT

분석은 UI 스레드에서 다음 순서로 수행한다.

```text
최신 모노 샘플 최대 1024개
→ 사전 계산된 1024개 Hann 계수 적용
→ in-place radix-2 FFT
→ 40 Hz~6 kHz 구간을 24개 로그 밴드로 집계
→ 0.0~1.0 표시값으로 정규화
```

FFT 작업 공간은 `std::array<std::complex<float>, 1024>`이며 heap 할당이 없다. Hann 계수, bit-reversal 인덱스와 밴드별 bin 범위는 컴파일 시 또는 분석기 초기화 시 한 번 계산한다. 콜백과 WASAPI 렌더 스레드에서는 FFT 함수가 호출되지 않는다.

창 최소화 시 `SetEnabled(false)`로 새 샘플 기록을 멈춘다. 다시 활성화할 때 sequence 기준을 현재 위치로 옮겨 최소화 중의 오래된 데이터를 표시하지 않는다.

## 7. 공통 PCM 브랜치와 오디오 전용 그래프

### 7.1 공통 브랜치

현재 두 런타임에 중복된 Sample Grabber, 48 kHz PCM media type, 콜백, Null Renderer 및 핀 연결을 `CaptureGraph`의 별도 소유 객체로 추출한다.

```cpp
struct PcmAudioBranchConfig {
    PcmRingBuffer& ring;
    AudioCaptureStats stats;
    std::atomic<uint64_t>& trackingStartMs;
    SpectrumSampleTap* spectrumTap;
    std::atomic<LONG>& allocatorFrames;
    std::atomic<LONG>& allocatorBuffers;
};

class PcmAudioBranch {
public:
    HRESULT Connect(IGraphBuilder& graph, IPin& sourcePin,
                    const PcmAudioBranchConfig& config);
    void DetachCallback() noexcept;
    void Reset() noexcept;
};
```

`PcmAudioBranch`가 Sample Grabber와 Null Renderer 관련 COM 참조 및 콜백 참조를 소유한다. `Reset`은 먼저 `SetCallback(nullptr, 0)`을 호출하고 핀과 필터를 역순으로 해제한다. 기존 영상+오디오 그래프와 오디오 전용 그래프 모두 이 객체를 사용한다.

### 7.2 오디오 전용 그래프

오디오 전용 실행은 다음 리소스만 생성한다.

```text
COM apartment
→ FilterGraph
→ 선택된 내장 또는 별도 오디오 입력 필터
→ PcmAudioBranch
→ 실행 및 stopEvent 대기
→ callback 분리
→ branch와 graph COM 객체 해제
→ CoUninitialize
```

코드에는 `MEDIATYPE_Video`, `VideoCaptureCallback`, `LatestVideoFrame`, `CompressedDecoder`, `D3D11Renderer`, D3D11 장치와 HWND 프리뷰 의존성이 없어야 한다. `CoUninitialize` 전에 `PcmAudioBranch::Reset()`과 `CaptureGraph::Reset()`을 명시적으로 완료한다.

CMake에는 오디오 전용 런타임 소스를 실제로 링크하지만 영상·D3D11 구현 파일을 포함하지 않는 독립 검증 타깃을 둔다. 이 타깃이 링크되면 오디오 전용 모듈 경계가 유지된 것으로 본다.

## 8. 테스트 계약

### 설정 저장

- 빈 INI는 VideoAndAudio, 좌우 100%, Stereo, unmuted 기본값을 제공한다.
- 모든 새 설정이 저장 후 복원된다.
- 알 수 없는 enum 문자열과 잘못된 숫자는 안전한 기본값으로 돌아간다.
- 기존 영상 설정은 오디오 모드 저장 후에도 유지된다.

### 믹서

- Stereo, Mono, LeftToBoth, RightToBoth, Swap의 정확한 샘플 결과
- 전체·좌·우 0%, 100%, 200% 조합
- 양수 및 음수 포화와 프레임당 한 번의 clipping 판정
- 기본 상태가 입력 샘플을 그대로 반환
- 원자 설정의 반복 읽기에서 각 필드가 허용 범위를 벗어나지 않음

### 지연 통계

- 2초 warmup 제외
- current/min/max/all-time average의 정확한 프레임 환산
- 최근 10초 버킷 만료
- UI reset 요청을 다음 Observe가 처리
- 출력 재연결 후 이전 표본 제거
- 생산자 Observe와 소비자 Snapshot 동시 반복에서 데이터 레이스 없는 계약

### 로그

- 비활성화 시 파일 미생성
- 시작 시 age/count/total-size 정리
- 쓰기 전 part 회전과 part 이름
- 최대 5개 및 총 10 MB 제한
- 가장 오래된 파일부터 삭제
- 정확한 이름만 삭제하며 유사 이름과 `smoke-test.log` 보존
- 열기·회전 실패 시 저장만 중지되고 stderr 출력 유지

### 스펙트럼

- 비활성 탭은 샘플을 기록하지 않음
- 콜백 간 decimation phase 유지
- overflow 후 최신 범위 유지
- 생산 중 덮어쓰기 감지는 결과 폐기
- 입력 PCM 바이트가 변하지 않음
- 100 Hz, 1 kHz, 5 kHz 신호의 최대 밴드가 순서대로 증가
- 출력 막대가 모두 0.0~1.0

### 그래프와 실시간 경로

- AudioOnly 정책은 video=false, audio=true, renderer=false
- 오디오 전용 링크 타깃에 영상·D3D11 소스가 없음
- 콜백 분리가 COM 객체 해제보다 먼저 실행됨
- 그래프 COM 해제가 `CoUninitialize`보다 먼저 실행됨
- 소스 검색으로 `AudioCaptureCallback`과 WASAPI 루프에 Logger, FFT, 새 wait, 새 mutex, per-packet allocation이 없음을 검사
- 애플리케이션에 재생용 `PcmRingBuffer` 소유자가 하나뿐임을 검사

## 9. 완료 조건

다음 조건을 모두 만족해야 Tasks 7~9로 진행할 수 있다.

- Release 빌드와 모든 CTest가 통과한다.
- `git diff --check`가 통과한다.
- 믹서와 지연 통계가 nullable 또는 미사용 코드가 아니라 실제 WASAPI 런타임에 연결된다.
- 로그가 정확한 파일만 대상으로 모든 제한을 시작 시점부터 적용한다.
- 스펙트럼 분석이 고정 1024-point FFT이며 실시간 스레드에서 호출되지 않는다.
- 두 캡처 모드가 동일한 PCM 브랜치 구현을 사용한다.
- 오디오 전용 검증 타깃이 영상·D3D11 소스 없이 링크된다.
- 독립 서브에이전트 리뷰에서 Critical 및 Important 항목이 0건이다.

## 10. 기존 문서와의 관계

이 문서는 기존 오디오 전용 설계를 대체하지 않는다. 기능과 사용자 경험은 `2026-08-15-audio-only-monitor-design.md`를 따르고, 1차 기반 구현의 기술적 세부사항이 충돌할 때는 이 보완 설계를 우선한다. 후속 구현 계획은 `0df31b5`를 시작점으로 이 문서의 완료 조건을 먼저 달성한 후 기존 Tasks 7~9로 복귀한다.
