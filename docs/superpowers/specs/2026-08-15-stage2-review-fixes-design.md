# Stage 2 Review Fixes Design

## 목적

2단계 파일 분리 리뷰에서 확인된 구조적 문제와 두 가지 경미한 문제를 수정한다. 가장 중요한 제품 목표인 캡처 보드 영상을 가능한 한 단순하고 낮은 지연으로 표시하는 동작은 변경하지 않는다.

이번 수정은 다음 세 항목으로 제한한다.

1. 로그 파일과 동기화 객체의 소유권을 `Logger` 객체로 이동한다.
2. 설정 왕복 테스트가 실행마다 고유한 임시 INI 파일을 사용하도록 한다.
3. `src/main.cpp`에 잘못 남은 PCM 링 버퍼 구역 주석을 제거한다.

## 변경하지 않는 범위

- 캡처, 디코드, 렌더링 및 오디오 콜백의 제어 흐름
- 비디오 프레임과 PCM 데이터의 큐, 복사, 잠금 및 메모리 할당 방식
- 로그 메시지의 문구, 출력 대상, flush 동작 및 저장 파일 이름 규칙
- INI 키, 기본값, 검증 규칙, 레거시 설정 마이그레이션 및 창 위치 저장 방식
- 사용자에게 보이는 프로그램 동작과 설정 형식

## 선택한 구조

`Logger` 객체가 선택적 저장 로그 파일과 이를 보호하는 mutex를 직접 소유한다. 현재 `main.cpp`가 사용하는 자유 함수는 제거하지 않고 기본 `Logger` 객체로 전달하는 호환 래퍼로 유지한다.

이 구조는 2단계 변경 범위를 작게 유지한다. 기존 호출부와 `#define fwprintf TeeFwprintf` 동작을 보존하면서도, 이후 모듈은 필요할 때 명시적인 `Logger&` 의존성을 받을 수 있다. 기본 객체와 래퍼는 전환 계층이며 로그 상태의 실제 소유자는 `Logger` 하나뿐이다.

## `Logger` 인터페이스와 소유권

`src/diagnostics/Logger.h`에 복사할 수 없는 `Logger` 클래스를 선언한다.

```cpp
class Logger {
public:
    Logger() = default;
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    bool Open(bool enabled);
    void Close();
    int Print(FILE* stream, const wchar_t* format, ...);
    void LogHr(const wchar_t* where, HRESULT hr);

private:
    friend int TeeFwprintf(FILE* stream, const wchar_t* format, ...);

    int PrintV(FILE* stream, const wchar_t* format, va_list args);

    FILE* savedLogFile_ = nullptr;
    std::mutex mutex_;
};
```

헤더는 위 선언에 필요한 `<cstdarg>`, `<cstdio>`, `<mutex>`, `<string>`, `<windows.h>`를 직접 포함한다. `Logger`는 파일 핸들과 mutex 때문에 복사를 금지한다. 소멸자는 `Close()`를 호출하여 열린 파일을 정리한다.

`Open(bool enabled)`의 의미는 현재 동작과 동일하다.

- `enabled == false`이면 아무 작업도 하지 않고 성공으로 취급한다.
- 파일이 이미 열렸으면 중복으로 열지 않는다.
- 사용자 데이터 및 로그 디렉터리를 준비한다.
- 기존 `LowLatencyCapture_YYYYMMDD_HHMMSS.log` 이름과 UTF-8 텍스트 모드를 사용한다.
- 파일 열기에 성공한 경우에만 저장 로그를 활성화하고 기존 안내 문구를 출력한다.
- 파일 열기에 실패해도 stderr 로깅은 계속 가능하다.

반환값은 로깅 활성화를 요청하지 않았거나 이미 파일이 열린 경우 `true`, 새 파일 열기에 성공한 경우 `true`, 파일 열기에 실패한 경우 `false`로 정의한다. 호환 래퍼 `OpenSavedLog`는 기존 `void` 시그니처와 실패 시 계속 실행하는 동작을 보존하기 위해 이 반환값을 사용하지 않는다.

`Print`는 현재 `TeeFwprintf`와 같은 순서로 동작한다.

1. mutex를 획득한다.
2. 전달받은 stream에 출력하고 flush한다.
3. 저장 로그가 열려 있고 stream과 다른 파일이면 같은 내용을 저장 로그에 출력하고 flush한다.
4. 최초 stream 출력의 반환값을 돌려준다.

가변 인수 처리는 공개 `Print`에서 `va_list`를 만들고 비공개 `PrintV`로 전달한다. 두 출력 대상에 같은 인수를 안전하게 사용하도록 `va_copy`를 유지한다.

`LogHr`는 기존 `HrText` 결과와 메시지 형식을 그대로 사용하여 `Print`로 출력한다. HRESULT 문자열 변환 함수 `HrText(HRESULT)`는 상태를 소유하지 않으므로 자유 함수로 유지한다.

## 호환 래퍼

기존 호출부를 대규모로 변경하지 않기 위해 다음 자유 함수 시그니처를 유지한다.

```cpp
int TeeFwprintf(FILE* stream, const wchar_t* format, ...);
std::wstring HrText(HRESULT hr);
void LogHr(const wchar_t* where, HRESULT hr);
void OpenSavedLog(bool enabled);
void CloseSavedLog();
```

`Logger.cpp` 안의 함수 지역 정적 객체로 기본 `Logger`를 제공한다. 래퍼는 로그 상태를 직접 소유하지 않고 해당 객체의 메서드만 호출한다. 함수 지역 정적 객체를 사용해 초기화 순서 문제를 피하고 프로그램 종료 시 소멸자가 파일을 닫게 한다. 기존 `wWinMain`의 명시적 `CloseSavedLog()` 호출도 그대로 유지하며, 중복 `Close()`는 안전한 no-op이어야 한다.

가변 인수 래퍼가 `Logger::Print`에 `...`를 다시 전달할 수 없으므로 `Logger`는 비공개 `PrintV(FILE*, const wchar_t*, va_list)` 호출 경로를 제공한다. `TeeFwprintf`만 friend로 지정하여 이 경로를 사용하고 `PrintV`는 공개 API에 노출하지 않는다.

## 동시성과 저지연 제약

현재 로그 출력과 같은 하나의 mutex만 사용한다. 추가 mutex, 작업 스레드, 비동기 큐 또는 버퍼를 도입하지 않는다.

`Logger`와 호환 래퍼를 다음 경로에서 새로 호출해서는 안 된다.

- DirectShow 샘플 콜백
- Media Foundation 디코더의 프레임 처리
- D3D11 텍스처 업로드와 present 루프
- WASAPI 오디오 콜백과 PCM 링 버퍼 읽기·쓰기

이번 수정은 기존 로그 호출의 수와 위치를 바꾸지 않는다. 따라서 정상 프레임 처리 비용과 지연 특성은 2단계 커밋과 동일해야 한다.

## 설정 테스트 임시파일

`tests/SettingsRoundTrip.cpp`의 고정 파일명은 병렬 실행 시 충돌할 수 있다. 테스트는 `GetTempPathW`와 `GetTempFileNameW`를 사용해 실행마다 고유한 경로를 만든다.

Win32 API가 생성한 빈 파일은 INI 저장 전에 그대로 사용해도 된다. 정상적인 테스트 종료 시 `DeleteFileW`로 제거하도록 작은 RAII 소유자를 사용한다.

```cpp
class TemporarySettingsFile {
public:
    TemporarySettingsFile();
    ~TemporarySettingsFile();
    const std::wstring& Path() const;

    TemporarySettingsFile(const TemporarySettingsFile&) = delete;
    TemporarySettingsFile& operator=(const TemporarySettingsFile&) = delete;

private:
    std::wstring path_;
};
```

생성자는 임시 경로 획득과 고유 파일 생성을 검증한다. 소멸자는 경로가 비어 있지 않으면 `DeleteFileW`를 호출한다. 현재 `Require` 실패는 `abort()`로 끝나므로 실패 시 소멸자가 실행된다고 가정하지 않는다. 이 경우 고유 파일 하나가 남을 수 있지만 다른 테스트 실행과 충돌하지 않는다. 테스트 본문의 설정 저장·복원·창 위치 확인 내용은 변경하지 않는다.

## 주석 정리

`src/main.cpp`에서 장치 moniker 함수 앞에 잘못 놓인 첫 번째 `Lock-protected PCM ring buffer` 구역 주석만 제거한다. 실제 PCM 링 버퍼 구현 앞의 동일한 구역 주석은 유지한다. 실행 코드에는 변화가 없어야 한다.

## 오류 처리

- 저장 로그 파일을 열지 못해도 애플리케이션 시작을 막지 않는다.
- `Logger::Close()`는 파일이 없는 경우 아무 작업도 하지 않는다.
- 임시 디렉터리 또는 임시 파일 생성 실패는 테스트 실패로 처리한다.
- 테스트 임시파일 삭제 실패는 제품 동작과 관계가 없으므로 별도 제품 코드로 전파하지 않는다.

## 검증 기준

다음 조건을 모두 충족해야 한다.

1. `Logger.cpp`에 독립적인 전역 `FILE*` 또는 전역 mutex가 남아 있지 않다.
2. 로그 파일과 mutex는 `Logger` 인스턴스의 멤버다.
3. 기존 자유 함수 호출부와 로그 출력 동작이 유지된다.
4. 설정 테스트가 고유한 임시파일을 사용하고 정상 종료 시 이를 제거한다.
5. 잘못 놓인 PCM 링 버퍼 주석만 제거된다.
6. 캡처·디코드·렌더링·오디오 핫패스의 실행 코드는 변경되지 않는다.
7. `SettingsRoundTripTests`가 통과한다.
8. Release x64 `/W4` 애플리케이션 빌드가 경고 없이 통과한다.
9. `tools/verify-refactor.ps1`와 `git diff --check`가 통과한다.

## 완료 결과

2단계의 외부 동작과 저지연 특성을 유지하면서 로그 리소스의 소유권이 명시된다. 이후 장치 열거와 캡처 모듈을 분리할 때 진단 경로는 필요에 따라 `Logger&`를 받을 수 있고, 기존 코드에는 호환 래퍼를 통해 점진적으로 전환할 수 있다.
