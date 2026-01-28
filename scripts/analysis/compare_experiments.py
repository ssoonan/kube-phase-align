#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
여러 실험 결과를 통합 분석하는 스크립트

사용법:
    python compare_experiments.py --multi experiments

설명:
    상위 폴더의 모든 하위 실험 디렉토리를 찾아서 모든 데이터를 하나로 합친 후
    전체 분포(PDF/CDF)와 통계(평균, 최대값, P99 등)를 표시합니다.

예시:
    # experiments 폴더의 모든 실험 통합 분석
    python compare_experiments.py --multi experiments

    # 특정 실험들만 통합 분석
    python compare_experiments.py exp1 exp2 exp3
"""

import pandas as pd
import matplotlib.pyplot as plt
import numpy as np
import os
import sys
import glob
import argparse
from pathlib import Path
import seaborn as sns

# Set style
plt.style.use('default')
sns.set_palette("husl")


def find_log_directories(parent_dir):
    """
    상위 디렉토리 안의 로그 파일이 있는 모든 하위 디렉토리를 찾습니다.

    Args:
        parent_dir: 검색할 상위 디렉토리

    Returns:
        로그 파일이 있는 하위 디렉토리 리스트
    """
    log_dirs = []

    # 1단계: 직접 parent_dir에 로그 파일이 있는지 확인
    csv_files = glob.glob(f"{parent_dir}/*_chain_*.csv") + glob.glob(f"{parent_dir}/*_task_*.csv")
    if csv_files:
        log_dirs.append(parent_dir)
        return log_dirs

    # 2단계: 하위 디렉토리들 검색
    try:
        for entry in os.scandir(parent_dir):
            if entry.is_dir():
                # 각 하위 디렉토리에서 로그 파일 확인
                subdir_csv = glob.glob(f"{entry.path}/*_chain_*.csv") + glob.glob(f"{entry.path}/*_task_*.csv")
                if subdir_csv:
                    log_dirs.append(entry.path)
    except PermissionError:
        print(f"⚠️  권한 없음: {parent_dir}")

    return sorted(log_dirs)


def load_e2e_data(log_dir, chain_id):
    """
    특정 디렉토리에서 E2E chain 데이터를 로드합니다.

    Args:
        log_dir: 로그 디렉토리 경로
        chain_id: Chain ID (1, 3, 4, 5)

    Returns:
        pd.DataFrame: E2E latency 데이터 (없으면 None)
    """
    csv_file = f"{log_dir}/e2e_chain_{chain_id}.csv"

    if not os.path.exists(csv_file):
        return None

    try:
        df = pd.read_csv(csv_file)

        # e2e_latency_us를 e2e_response_time_us로 통일
        if 'e2e_latency_us' in df.columns:
            df['e2e_response_time_us'] = df['e2e_latency_us']

        # Warm-up 제거: 첫 번째 arrival_time_us의 모든 레코드 제외
        if 'arrival_time_us' in df.columns and len(df) > 0:
            first_arrival = df['arrival_time_us'].iloc[0]
            df = df[df['arrival_time_us'] != first_arrival].reset_index(drop=True)

        # Outlier 제거 (>1000ms)
        if 'e2e_response_time_us' in df.columns:
            df = df[df['e2e_response_time_us'] <= 1000000].reset_index(drop=True)

        return df

    except Exception as e:
        print(f"⚠️  E2E Chain {chain_id} 로드 실패 ({log_dir}): {e}")
        return None


def load_individual_task_data(log_dir, task_name):
    """
    특정 디렉토리에서 Individual task 데이터를 로드합니다.

    Args:
        log_dir: 로그 디렉토리 경로
        task_name: Task 이름 (detection, lidar-grabber, etc.)

    Returns:
        pd.DataFrame: Response time 데이터 (없으면 None)
    """
    csv_file = f"{log_dir}/individual_task_{task_name}.csv"

    if not os.path.exists(csv_file):
        return None

    try:
        df = pd.read_csv(csv_file)

        # Warm-up 제거: 첫 2개 샘플 제외
        if len(df) > 2:
            df = df.iloc[2:].reset_index(drop=True)

        # Outlier 제거 (>1000ms)
        if 'response_time_us' in df.columns:
            df = df[df['response_time_us'] <= 1000000].reset_index(drop=True)

        return df

    except Exception as e:
        print(f"⚠️  Individual Task {task_name} 로드 실패 ({log_dir}): {e}")
        return None


def plot_e2e_aggregated(all_data, chain_id, output_dir, num_experiments):
    """
    모든 실험의 E2E latency를 합쳐서 전체 분포를 보여주는 그래프를 생성합니다.

    Args:
        all_data: 모든 실험 데이터를 합친 DataFrame
        chain_id: Chain ID
        output_dir: 출력 디렉토리
        num_experiments: 실험 개수
    """
    if all_data is None or len(all_data) == 0:
        print(f"⚠️  Chain {chain_id}: 데이터가 없습니다.")
        return

    # Chain 이름 매핑
    chain_names = {
        1: "LiDAR → Localization → EKF → Planner",
        3: "SFM → Planner",
        4: "Lane → Planner",
        5: "Detection → Planner"
    }
    chain_name = chain_names.get(chain_id, f"Chain {chain_id}")

    if 'e2e_response_time_us' not in all_data.columns:
        print(f"⚠️  Chain {chain_id}: e2e_response_time_us 컬럼이 없습니다.")
        return

    latencies_ms = all_data['e2e_response_time_us'] / 1000.0

    # 통계 계산
    mean_val = latencies_ms.mean()
    median_val = latencies_ms.median()
    max_val = latencies_ms.max()
    min_val = latencies_ms.min()
    p99_val = np.percentile(latencies_ms, 99)
    p95_val = np.percentile(latencies_ms, 95)
    std_val = latencies_ms.std()

    print(f"   총 샘플 수: {len(latencies_ms)}개 (from {num_experiments} experiments)")
    print(f"   Mean: {mean_val:.2f}ms, Median: {median_val:.2f}ms, Std: {std_val:.2f}ms")
    print(f"   Min: {min_val:.2f}ms, Max: {max_val:.2f}ms")
    print(f"   P95: {p95_val:.2f}ms, P99: {p99_val:.2f}ms")

    fig, axes = plt.subplots(2, 1, figsize=(14, 10))

    # 1. Histogram (PDF)
    ax1 = axes[0]
    ax1.hist(latencies_ms, bins=100, alpha=0.7, color='steelblue', edgecolor='black')
    ax1.axvline(mean_val, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val:.2f}ms')
    ax1.axvline(max_val, color='darkred', linestyle='--', linewidth=2, label=f'Max: {max_val:.2f}ms')
    ax1.axvline(p99_val, color='orange', linestyle='--', linewidth=2, label=f'P99: {p99_val:.2f}ms')

    ax1.set_xlabel('E2E Latency (ms)', fontsize=12)
    ax1.set_ylabel('Frequency', fontsize=12)
    ax1.set_title(f'E2E Latency Distribution: {chain_name}\n({num_experiments} experiments, {len(latencies_ms)} samples)',
                  fontsize=14, fontweight='bold')
    ax1.legend(fontsize=11)
    ax1.grid(True, alpha=0.3)

    # 2. CDF
    ax2 = axes[1]
    sorted_data = np.sort(latencies_ms)
    cdf = np.arange(1, len(sorted_data) + 1) / len(sorted_data)
    ax2.plot(sorted_data, cdf, color='steelblue', linewidth=2)
    ax2.axvline(mean_val, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val:.2f}ms')
    ax2.axvline(max_val, color='darkred', linestyle='--', linewidth=2, label=f'Max: {max_val:.2f}ms')
    ax2.axvline(p99_val, color='orange', linestyle='--', linewidth=2, label=f'P99: {p99_val:.2f}ms')

    ax2.set_xlabel('E2E Latency (ms)', fontsize=12)
    ax2.set_ylabel('CDF', fontsize=12)
    ax2.set_title(f'E2E Latency CDF: {chain_name}', fontsize=14, fontweight='bold')
    ax2.legend(fontsize=11)
    ax2.grid(True, alpha=0.3)

    plt.tight_layout()

    # 저장
    output_path = Path(output_dir)
    output_path.mkdir(parents=True, exist_ok=True)
    filename = output_path / f"e2e_chain_{chain_id}_aggregated.png"
    plt.savefig(filename, dpi=300, bbox_inches='tight')
    print(f"📊 저장: {filename}")
    plt.close()


def plot_individual_task_aggregated(all_data, task_name, output_dir, num_experiments):
    """
    모든 실험의 Individual task response time을 합쳐서 전체 분포를 보여주는 그래프를 생성합니다.

    Args:
        all_data: 모든 실험 데이터를 합친 DataFrame
        task_name: Task 이름
        output_dir: 출력 디렉토리
        num_experiments: 실험 개수
    """
    if all_data is None or len(all_data) == 0:
        print(f"⚠️  Task {task_name}: 데이터가 없습니다.")
        return

    if 'response_time_us' not in all_data.columns:
        print(f"⚠️  Task {task_name}: response_time_us 컬럼이 없습니다.")
        return

    response_ms = all_data['response_time_us'] / 1000.0

    # 통계 계산
    mean_val = response_ms.mean()
    median_val = response_ms.median()
    max_val = response_ms.max()
    min_val = response_ms.min()
    p99_val = np.percentile(response_ms, 99)
    p95_val = np.percentile(response_ms, 95)
    std_val = response_ms.std()

    print(f"   총 샘플 수: {len(response_ms)}개 (from {num_experiments} experiments)")
    print(f"   Mean: {mean_val:.2f}ms, Median: {median_val:.2f}ms, Std: {std_val:.2f}ms")
    print(f"   Min: {min_val:.2f}ms, Max: {max_val:.2f}ms")
    print(f"   P95: {p95_val:.2f}ms, P99: {p99_val:.2f}ms")

    fig, axes = plt.subplots(2, 1, figsize=(14, 10))

    # 1. Histogram (PDF)
    ax1 = axes[0]
    ax1.hist(response_ms, bins=100, alpha=0.7, color='seagreen', edgecolor='black')
    ax1.axvline(mean_val, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val:.2f}ms')
    ax1.axvline(max_val, color='darkred', linestyle='--', linewidth=2, label=f'Max: {max_val:.2f}ms')
    ax1.axvline(p99_val, color='orange', linestyle='--', linewidth=2, label=f'P99: {p99_val:.2f}ms')

    ax1.set_xlabel('Response Time (ms)', fontsize=12)
    ax1.set_ylabel('Frequency', fontsize=12)
    ax1.set_title(f'Individual Task Response Time Distribution: {task_name.title()}\n({num_experiments} experiments, {len(response_ms)} samples)',
                  fontsize=14, fontweight='bold')
    ax1.legend(fontsize=11)
    ax1.grid(True, alpha=0.3)

    # 2. CDF
    ax2 = axes[1]
    sorted_data = np.sort(response_ms)
    cdf = np.arange(1, len(sorted_data) + 1) / len(sorted_data)
    ax2.plot(sorted_data, cdf, color='seagreen', linewidth=2)
    ax2.axvline(mean_val, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val:.2f}ms')
    ax2.axvline(max_val, color='darkred', linestyle='--', linewidth=2, label=f'Max: {max_val:.2f}ms')
    ax2.axvline(p99_val, color='orange', linestyle='--', linewidth=2, label=f'P99: {p99_val:.2f}ms')

    ax2.set_xlabel('Response Time (ms)', fontsize=12)
    ax2.set_ylabel('CDF', fontsize=12)
    ax2.set_title(f'Individual Task Response Time CDF: {task_name.title()}', fontsize=14, fontweight='bold')
    ax2.legend(fontsize=11)
    ax2.grid(True, alpha=0.3)

    plt.tight_layout()

    # 저장
    output_path = Path(output_dir)
    output_path.mkdir(parents=True, exist_ok=True)
    filename = output_path / f"individual_task_{task_name}_aggregated.png"
    plt.savefig(filename, dpi=300, bbox_inches='tight')
    print(f"📊 저장: {filename}")
    plt.close()


def main():
    parser = argparse.ArgumentParser(
        description='여러 실험 결과를 통합 분석 (모든 데이터를 합쳐서 전체 분포 표시)',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
예시:
    # experiments 폴더의 모든 실험 통합 분석
    python compare_experiments.py --multi experiments

    # 특정 실험들만 통합 분석
    python compare_experiments.py exp1 exp2 exp3
        """
    )
    parser.add_argument('--multi', action='store_true',
                        help='상위 폴더의 모든 하위 디렉토리를 자동 탐색')
    parser.add_argument('directories', nargs='+',
                        help='분석할 실험 디렉토리 (여러 개 가능)')
    parser.add_argument('--output', default='data/comparisons',
                        help='출력 디렉토리 (기본값: data/comparisons)')

    args = parser.parse_args()

    # 디렉토리 수집
    all_log_dirs = []

    if args.multi:
        print("🚀 다중 실험 비교 모드 (자동 탐색)")
        print(f"📁 상위 폴더 수: {len(args.directories)}개")
        print("="*60)

        for parent_dir in args.directories:
            if not os.path.exists(parent_dir):
                print(f"⚠️  디렉토리를 찾을 수 없습니다. 건너뜁니다: {parent_dir}")
                continue

            print(f"\n🔍 '{parent_dir}' 에서 로그 디렉토리 검색 중...")
            found_dirs = find_log_directories(parent_dir)

            if found_dirs:
                print(f"   ✅ {len(found_dirs)}개 디렉토리 발견:")
                for d in found_dirs:
                    print(f"      - {d}")
                all_log_dirs.extend(found_dirs)
            else:
                print(f"   ⚠️  로그 파일이 있는 하위 디렉토리를 찾을 수 없습니다.")
    else:
        # 주어진 디렉토리들을 직접 사용
        print("🚀 실험 비교 모드")
        print(f"📁 실험 디렉토리 수: {len(args.directories)}개")
        print("="*60)

        for directory in args.directories:
            if os.path.exists(directory):
                all_log_dirs.append(directory)
            else:
                print(f"⚠️  디렉토리를 찾을 수 없습니다. 건너뜁니다: {directory}")

    if not all_log_dirs:
        print("\n❌ 분석할 로그 디렉토리를 찾을 수 없습니다.")
        sys.exit(1)

    print(f"\n📊 총 {len(all_log_dirs)}개 실험을 비교합니다:")
    for d in all_log_dirs:
        print(f"   - {d}")
    print("="*60)

    # Chain IDs와 Task names 정의 (canbus, dasm 추가)
    chain_ids = [1, 3, 4, 5]
    task_names = ['detection', 'lidar-grabber', 'localization', 'ekf', 'sfm', 'lane', 'planner', 'canbus', 'dasm']

    # E2E Chain 통합 분석
    print("\n📊 E2E Chain 통합 분석...")
    for chain_id in chain_ids:
        print(f"\n🔍 Chain {chain_id} 데이터 수집 중...")
        all_chain_data = []

        for log_dir in all_log_dirs:
            df = load_e2e_data(log_dir, chain_id)
            if df is not None and len(df) > 0:
                all_chain_data.append(df)

        if all_chain_data:
            # 모든 데이터를 하나로 합치기
            combined_df = pd.concat(all_chain_data, ignore_index=True)
            plot_e2e_aggregated(combined_df, chain_id, args.output, len(all_chain_data))
        else:
            print(f"   ⚠️  데이터 없음")

    # Individual Task 통합 분석
    print("\n📊 Individual Task 통합 분석...")
    for task_name in task_names:
        print(f"\n🔍 Task '{task_name}' 데이터 수집 중...")
        all_task_data = []

        for log_dir in all_log_dirs:
            df = load_individual_task_data(log_dir, task_name)
            if df is not None and len(df) > 0:
                all_task_data.append(df)

        if all_task_data:
            # 모든 데이터를 하나로 합치기
            combined_df = pd.concat(all_task_data, ignore_index=True)
            plot_individual_task_aggregated(combined_df, task_name, args.output, len(all_task_data))
        else:
            print(f"   ⚠️  데이터 없음")

    print(f"\n✅ 모든 통합 분석이 완료되었습니다!")
    print(f"📁 {args.output}/ 폴더에서 생성된 그래프를 확인하세요.")
    print(f"\n📈 생성된 그래프는 {len(all_log_dirs)}개 실험의 모든 데이터를 합친 결과입니다.")


if __name__ == "__main__":
    main()
