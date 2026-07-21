# Skill: Analyze Results

당신은 실험 결과를 분석하고 비교하는 전문가입니다.

## 분석 순서

### 1. 개별 실험 분석 (Native 환경)

#### 1.1 Python 분석 스크립트 실행

```bash
python experiments/analysis/run_analysis.py logs/
```

**생성 파일**:
- `logs/statistics.csv`: Chain별 통계 요약
- `logs/plots/*.png`: 히스토그램 및 시계열 플롯

**소요 시간**: 약 10-30초 (로그 크기에 따라)

#### 1.2 통계 CSV 확인

```
Read: logs/statistics.csv
```

**예상 내용**:
```csv
chain_id,metric,value
1,mean,155.23
1,median,154.87
1,std,8.45
1,min,142.10
1,max,215.89
1,p50,154.87
1,p95,170.12
1,p99,180.45
1,p999,195.23
```

**주요 지표**:
- **Mean/Median**: 평균 E2E latency
- **Std**: 변동성 (낮을수록 예측 가능)
- **p99, p999**: Worst-case latency (실시간 시스템 중요)
- **Max**: 관측된 최대 latency

#### 1.3 플롯 확인

```bash
ls -lh logs/plots/
```

**생성 파일**:
- `chain_1_e2e_hist.png`: Chain 1 E2E latency 히스토그램
- `chain_3_e2e_hist.png`: Chain 3 히스토그램
- `chain_4_e2e_hist.png`: Chain 4 히스토그램
- `chain_5_e2e_hist.png`: Chain 5 히스토그램
- `*_timeseries.png`: 시계열 플롯 (latency over time)

**Image 확인**:
```
Read: logs/plots/chain_1_e2e_hist.png
```

---

### 2. K8s 실험 결과 분석

#### 2.1 Percentile 분석 실행

```bash
python experiments/analysis/chain_percentile_analysis.py experiments/experiment_YYYYMMDD_HHMMSS_*
```

**참고**: 여러 실험 디렉토리를 한 번에 분석 가능 (wildcard 사용)

**예시**:
```bash
python experiments/analysis/chain_percentile_analysis.py \
    experiments/experiment_20260114_120000_baseline_scenario1 \
    experiments/experiment_20260114_130000_inphase_scenario1
```

#### 2.2 Percentile CSV 확인

```
Read: experiments/experiment_20260114_120000_baseline_scenario1/chain_percentiles.csv
```

**예상 내용**:
```csv
chain_id,run_id,p50,p95,p99,p999,max
1,1,150.2,180.5,195.3,210.8,350.4
1,2,148.9,179.2,193.1,208.5,380.2
1,3,149.5,180.0,194.2,209.1,325.7
...
1,20,150.1,179.8,194.8,210.2,365.1
```

**분석 포인트**:
- **p50-p99 일관성**: Baseline과 In-Phase 비교
- **Max 변동성**: Baseline은 크게 변동, In-Phase는 안정적
- **Run 간 차이**: Phase alignment 효과 확인

#### 2.3 비교 분석

**Baseline vs In-Phase**:

```bash
# Baseline 통계
Read: experiments/experiment_*_baseline_*/chain_percentiles.csv

# In-Phase 통계
Read: experiments/experiment_*_inphase_*/chain_percentiles.csv
```

**주요 비교 지표**:

| Metric | Baseline | In-Phase | Interpretation |
|--------|----------|----------|----------------|
| p50 (median) | 150.2 μs | 150.1 μs | 중앙값은 비슷 |
| p99 | 195.3 μs | 195.2 μs | 99%tile도 유사 |
| max (run 1) | 350.4 μs | 215.8 μs | **Max 크게 감소** |
| max (run 2) | 380.2 μs | 216.1 μs | **안정적** |
| max std dev | 25.7 μs | 0.3 μs | **변동성 제거** |

**결론**:
- **Data age 변이 제거**: In-Phase에서 max 값이 일정
- **Worst-case 예측 가능**: Real-time scheduling에 유리

---

### 3. 로그 파일 직접 확인

#### 3.1 E2E Response Time

```
Read: logs/e2e_response_chain_1.txt
```

**포맷**:
```
planner,chain_id=1,chain_type=FULL,producer_task_id=3,planner_task_id=68,arrival_time_us=1000123.45,end_time_us=1000278.90,e2e_response_time_us=155.45
```

**확인 사항**:
- `producer_task_id`: Chain 시작 task의 ID
- `planner_task_id`: Planner의 ID (SINK)
- `e2e_response_time_us`: 전체 chain latency

#### 3.2 Individual Task Response Time

```
Read: logs/individual_response_chain_1.txt
```

**포맷**:
```
lidar-grabber,chain_id=1,id=1,arrival_time_us=1000000.00,end_time_us=1000045.23,response_time_us=45.23
localization,chain_id=1,id=1,arrival_time_us=1000000.00,end_time_us=1000078.56,response_time_us=78.56
ekf,chain_id=1,id=1,arrival_time_us=1000000.00,end_time_us=1000125.34,response_time_us=125.34
```

**분석**:
- 각 task별 response time 확인
- Deadline miss 여부 확인 (response_time > period)

#### 3.3 Middle Task Response Time

```
Read: logs/middle_response_chain_1.txt
```

**포맷**:
```
localization,prev_task_id=1,prev_arrival_time_us=1000000.00,partial_response_time_us=78.56
ekf,prev_task_id=2,prev_arrival_time_us=1000045.23,partial_response_time_us=80.11
```

**용도**: Task 간 통신 latency 분석

---

### 4. Pod 상태 확인 (K8s)

#### 4.1 현재 Pod 상태

```bash
kubectl get pods -n rtacc
```

**예상 출력**:
```
NAME                            READY   STATUS      RESTARTS   AGE
detection-xxx                   0/1     Completed   0          5m
lidar-grabber-xxx               0/1     Completed   0          5m
planner-xxx                     0/1     Completed   0          5m
logger-server-xxx               1/1     Running     0          30m
phase-daemon-xxx                1/1     Running     0          30m
```

**확인 사항**:
- Task pods: `Completed` 상태 (정상 종료)
- Logger/Daemon: `Running` 상태 (계속 실행)

#### 4.2 Pod 로그 확인

```bash
kubectl logs <pod-name> -n rtacc --tail=100
```

**예시**:
```bash
kubectl logs detection-12345-abcde -n rtacc --tail=100
```

**확인 내용**:
- Phase alignment 메시지
- Task execution 로그
- 에러 메시지 확인

#### 4.3 여러 Pod 동시 확인

```bash
# 모든 detection pod 로그
kubectl logs -n rtacc -l app=detection --tail=50

# 모든 task pod 로그 (최근 실행)
kubectl get pods -n rtacc --sort-by=.metadata.creationTimestamp
```

---

### 5. 고급 분석

#### 5.1 Deadline Miss 확인

```bash
grep "deadline" logs/individual_response_chain_*.txt
```

**없어야 정상**: Deadline miss가 없어야 함

**발생 시 확인**:
- CPU 주파수가 고정되었는지
- 다른 프로세스가 CPU 사용 중인지
- RT scheduler 설정 확인

#### 5.2 Chain별 Response Time 분포

```bash
# Chain 1 (LiDAR chain) 분포
awk -F',' '/chain_id=1/ {print $NF}' logs/e2e_response_chain_1.txt | \
    sed 's/e2e_response_time_us=//' | sort -n
```

**분석**: Min/Max/Median 수동 확인

#### 5.3 시계열 분석

```bash
# Arrival time 순으로 정렬하여 시간에 따른 latency 변화 확인
awk -F',' '/chain_id=1/ {print $5, $NF}' logs/e2e_response_chain_1.txt | \
    sed 's/arrival_time_us=//; s/e2e_response_time_us=//' | \
    head -100
```

**용도**: Warm-up 효과, Phase misalignment 패턴 확인

---

### 6. 시각화 및 보고서

#### 6.1 히스토그램 비교

```bash
# Baseline
Read: logs/k8s/experiment_*_baseline_*/plots/chain_1_e2e_hist.png

# In-Phase
Read: logs/k8s/experiment_*_inphase_*/plots/chain_1_e2e_hist.png
```

**비교 포인트**:
- **분포 형태**: Baseline은 긴 꼬리(long tail), In-Phase는 tight distribution
- **Max 위치**: Baseline은 오른쪽으로 확장, In-Phase는 제한됨

#### 6.2 CDF (Cumulative Distribution Function)

Python에서 CDF 생성:

```bash
python experiments/analysis/plot_cdf.py \
    logs/k8s/experiment_*_baseline_*/e2e_response_chain_1.txt \
    logs/k8s/experiment_*_inphase_*/e2e_response_chain_1.txt \
    --output logs/plots/cdf_comparison.png
```

**해석**:
- CDF가 빠르게 1에 도달 → 낮은 변동성
- CDF가 천천히 증가 → 높은 변동성

#### 6.3 Box Plot (Run별 비교)

```bash
python experiments/analysis/plot_boxplot.py \
    experiments/experiment_*_baseline_*/chain_percentiles.csv \
    --output logs/plots/baseline_boxplot.png

python experiments/analysis/plot_boxplot.py \
    experiments/experiment_*_inphase_*/chain_percentiles.csv \
    --output logs/plots/inphase_boxplot.png
```

**비교**:
- Baseline: Box가 넓고 outliers 많음
- In-Phase: Box가 좁고 outliers 거의 없음

---

## 결과 해석 가이드

### 1. E2E Latency 분석

**정상 범위** (Chain 1 - LiDAR chain):
- p50: ~150 μs
- p99: ~195 μs
- max: <250 μs (In-Phase), <400 μs (Baseline)

**비정상 징후**:
- p50 > 200 μs → Task execution time이 예상보다 김
- max > 500 μs → Severe data age 변이 또는 scheduling 문제

### 2. Phase Alignment 효과

**성공적인 Phase Alignment**:
- Run 간 max 변동 < 5 μs
- Baseline 대비 max 감소 > 30%
- p99.9과 max 차이 < 10 μs

**실패한 Phase Alignment**:
- Run 간 max 변동 > 50 μs
- Baseline과 max 차이 < 10%
- Phase daemon 로그에 에러 있음

### 3. Individual Task 분석

**정상 Response Time**:
- lidar-grabber: ~45 μs
- localization: ~78 μs
- ekf: ~125 μs
- detection: ~145 μs
- sfm: ~120 μs
- lane: ~90 μs

**비정상 징후**:
- Response time > period → Deadline miss
- Response time 급증 → CPU throttling 또는 간섭

---

## 문제 해결

### 분석 스크립트 실패

**원인**: 로그 파일이 없거나 포맷 불일치

**확인**:
```bash
ls -lh logs/*.txt
head -5 logs/e2e_response_chain_1.txt
```

**해결**: 로그 재생성 (실험 재실행)

### 플롯 생성 실패

**원인**: matplotlib 설치 안 됨

**해결**:
```bash
pip install matplotlib pandas numpy
```

### CSV 파일이 비어있음

**원인**: 로그에 데이터 없음

**확인**:
```bash
wc -l logs/e2e_response_chain_*.txt
```

**해결**: 실험 시간을 늘려서 재실행

---

## 다음 단계

- K8s 실험 실행: `/run-k8s-experiment`
- Native 실험 실행: `/run-native-experiment`
- 정리 작업: `/cleanup-all`
