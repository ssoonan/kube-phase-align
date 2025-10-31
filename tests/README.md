# TaskRunner Test Suite

이 테스트 스위트는 Chain 1 시나리오 (lidar -> localization -> ekf -> planner)를 기반으로 TaskRunner 시스템의 핵심 기능들을 검증합니다.

## 테스트 개요

### 🎯 테스트 목표
- **Non-blocking UDP 통신** 검증
- **E2E latency 측정** 정확성 검증
- **Async UDP 로깅** 성능 검증
- **TaskHeader 데이터 전달** 무결성 검증
- **Chain data 누적** 기능 검증

### 📋 테스트 범위

#### 1. TaskHeader 테스트 (`test_task_header.cpp`)
- ✅ TaskHeader/TaskInfo 기본 생성 및 크기 검증
- ✅ CumulativeChainData 추가/조회 기능
- ✅ TaskDataBuffer 초기화 및 파싱
- ✅ E2E latency 계산 로직
- ✅ Raw buffer 직렬화/역직렬화

#### 2. UDP 통신 테스트 (`test_udp_communication.cpp`)
- ✅ 기본 초기화 및 non-blocking 동작 검증
- ✅ TaskHeader 송수신 검증
- ✅ Chain 데이터 progression 테스트 (lidar -> localization)
- ✅ Multiple source 수신 테스트 (planner 시나리오)
- ✅ 통신 latency 측정

#### 3. Async 로깅 테스트 (`test_async_logging.cpp`)
- ✅ Individual/Middle/E2E 로깅 타입 검증
- ✅ Chain 1 완전 시나리오 로깅
- ✅ LogMessage 프로토콜 검증 (256 bytes)
- ✅ 메시지 sequence number 검증
- ✅ 로깅 성능 측정 (< 100µs 목표)

#### 4. 전체 Chain 시나리오 테스트 (`test_chain_scenario.cpp`)
- ✅ 완전한 Chain 1 실행 시뮬레이션
- ✅ Task 시뮬레이터를 통한 SOURCE/MIDDLE/SINK 동작
- ✅ Async 로깅 통합 테스트
- ✅ Timing 정확도 및 지터 측정
- ✅ 데이터 무결성 검증

## 🚀 테스트 실행 방법

### 1. 의존성 설치
```bash
# Ubuntu/Debian
sudo apt-get install libgtest-dev libyaml-cpp-dev nlohmann-json3-dev libspdlog-dev

# 또는 자동 설치
cd /home/rtos-ubuntu/Desktop/project/WATERS2019toLinux/task-runner
./build.sh deps
```

### 2. 테스트 빌드 및 실행
```bash
# 테스트 빌드
cd tests
./test_build.sh

# 또는 수동 빌드
mkdir -p ../build/tests
cd ../build/tests
cmake ../../tests -DCMAKE_BUILD_TYPE=Debug
make -j$(nproc)

# 테스트 실행
./task_runner_tests
```

### 3. 개별 테스트 실행
```bash
# 특정 테스트만 실행
./task_runner_tests --gtest_filter="TaskHeaderTest.*"
./task_runner_tests --gtest_filter="UDPCommunicationTest.*"
./task_runner_tests --gtest_filter="AsyncLoggingTest.*"
./task_runner_tests --gtest_filter="Chain1ScenarioTest.*"
```

## 📊 예상 테스트 결과

### Chain 1 시나리오 성능 지표
- **Individual task response time**: 10-20ms (시뮬레이션)
- **E2E latency**: 50-100ms (4개 task 체인)
- **UDP 통신 latency**: < 10ms (localhost)
- **Async 로깅 시간**: < 100µs
- **Timing jitter**: < 20ms (테스트 환경)

### 검증 포인트
1. **Non-blocking 동작**: Poll 함수가 즉시 반환
2. **데이터 무결성**: TaskHeader와 payload 정확한 전달
3. **Chain 누적**: CumulativeChainData에 모든 task 정보 포함
4. **E2E 정확성**: Chain 시작부터 planner 완료까지 측정
5. **로깅 성능**: UDP 전송이 실시간 성능에 영향 없음

## 🔧 Mock 객체

### MockScheduler
- 실제 스케줄링 없이 테스트용 대기
- Real-time 권한 불필요
- Cycle 카운팅 및 설정 저장

### TestUtils
- UDP 테스트 서버
- 테스트 데이터 생성
- Timing 통계 계산
- Payload 비교 유틸리티

## 📝 테스트 시나리오 상세

### Chain 1 Complete Scenario
```
1. Lidar-grabber (SOURCE)
   ├─ 15ms 실행 시뮬레이션
   ├─ TaskHeader 생성 (chain_id=1, task_id=1)
   └─ 24KB payload 전송

2. Localization (MIDDLE)
   ├─ Lidar 데이터 수신
   ├─ 10ms 실행 시뮬레이션
   ├─ CumulativeChainData 생성 (lidar + localization)
   └─ 32KB payload 전송

3. EKF (MIDDLE)
   ├─ Localization 데이터 수신
   ├─ 10ms 실행 시뮬레이션
   ├─ CumulativeChainData 확장 (lidar + localization + ekf)
   └─ 5KB payload 전송

4. Planner (SINK)
   ├─ EKF 데이터 수신
   ├─ 20ms 실행 시뮬레이션
   ├─ E2E latency 계산
   └─ E2E 로깅
```

### 로깅 검증 시나리오
```
Expected Log Messages (7개):
├─ Individual: lidar-grabber (chain_id=1, response_time=15ms)
├─ Individual: localization (chain_id=1, response_time=10ms)
├─ Middle: localization (partial_rt=25ms from chain start)
├─ Individual: ekf (chain_id=1, response_time=10ms)
├─ Middle: ekf (partial_rt=35ms from chain start)
├─ Individual: planner (chain_id=1, response_time=20ms)
└─ E2E: planner (chain_id=1, e2e_rt=55ms, type=FULL)
```

## 🏁 성공 기준

테스트가 성공적으로 통과하면 다음이 검증됩니다:

1. ✅ **TaskHeader 프로토콜**: C 시스템과 호환되는 데이터 구조
2. ✅ **Non-blocking UDP**: 실시간 성능에 영향 없는 통신
3. ✅ **Chain data 무결성**: 데이터가 chain을 통해 정확히 전달
4. ✅ **E2E latency 측정**: 정확한 end-to-end 지연 시간 계산
5. ✅ **Async 로깅**: 파일 I/O 없이 빠른 로깅 수행

이 테스트들이 통과하면 실제 .cpp 구현을 시작할 준비가 완료됩니다!