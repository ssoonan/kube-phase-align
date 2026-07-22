#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Chain별 Data Age (E2E Latency) 시나리오 비교 스크립트

사용법:
    python chain_comparison_analysis.py <exp1_dir> <exp2_dir> [exp3_dir]

    exp1_dir: vanilla (no hook) 실험 폴더
    exp2_dir: legacy OCI startContainer hook 실험 폴더
    exp3_dir: proposed clock_nanosleep interposition 실험 폴더 (선택사항)

예시:
    # 3개 시나리오 비교
    python chain_comparison_analysis.py \
        ../../experiments/experiment_<timestamp>_vanilla \
        ../../experiments/experiment_<timestamp>_oci-hook \
        ../../experiments/experiment_<timestamp>_proposed

    # 2개 시나리오 비교 (proposed 없을 때)
    python chain_comparison_analysis.py \
        ../../experiments/experiment_<timestamp>_vanilla \
        ../../experiments/experiment_<timestamp>_oci-hook

출력:
    - data/chain_comparison/comparison_boxplot_chain_N.png (N=1-5)
    - data/chain_comparison/comparison_stats.csv
"""

import os
import sys
import glob
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from pathlib import Path
from collections import defaultdict

# Matplotlib 한글 폰트 설정
plt.rcParams['font.family'] = 'DejaVu Sans'
plt.rcParams['axes.unicode_minus'] = False


class ChainComparisonAnalyzer:
    """Chain별 Data Age 시나리오 비교 분석기"""

    def __init__(self, exp_dirs, scenario_names, output_dir="data/chain_comparison"):
        """
        Args:
            exp_dirs: List of 3 experiment folder paths
            scenario_names: List of scenario names
            output_dir: Output directory path
        """
        self.exp_dirs = exp_dirs
        self.scenario_names = scenario_names
        self.output_dir = output_dir
        self.data = defaultdict(dict)  # {chain_id: {scenario_name: [100 max values in ms]}}
        self.stats = defaultdict(dict)  # {chain_id: {scenario_name: {'mean': X, 'std': Y}}}

        # Chain 이름 매핑
        self.chain_names = {
            1: "LiDAR",
            2: "CAN",
            3: "SFM",
            4: "Lane",
            5: "Detection"
        }

        # 출력 디렉토리 생성
        Path(output_dir).mkdir(parents=True, exist_ok=True)

    def load_max_values(self, exp_dir, scenario_name):
        """
        Load max e2e_latency values from all 100 runs for all chains

        Args:
            exp_dir: Experiment directory path
            scenario_name: Scenario name for labeling

        Returns:
            {chain_id: [max values in ms]}
        """
        print(f"\n📂 Loading data from: {scenario_name}")
        print(f"   Path: {exp_dir}")

        # scenario1_run_N 디렉토리 찾기
        run_dirs = sorted(glob.glob(f"{exp_dir}/scenario1_run_*"))

        if not run_dirs:
            print(f"⚠️  No scenario runs found in {exp_dir}")
            return {}

        print(f"   Found {len(run_dirs)} runs")

        # Chain별로 max 값 수집
        chain_max_values = defaultdict(list)

        for run_dir in run_dirs:
            run_name = os.path.basename(run_dir)

            # 각 chain의 e2e CSV 파일 읽기
            for chain_id in range(1, 6):  # Chain 1-5
                csv_path = os.path.join(run_dir, f"e2e_chain_{chain_id}.csv")

                if not os.path.exists(csv_path):
                    print(f"⚠️  Missing file: {csv_path}")
                    continue

                try:
                    # CSV 읽기
                    df = pd.read_csv(csv_path)

                    # e2e_latency_us 컬럼 확인
                    if 'e2e_latency_us' not in df.columns:
                        print(f"⚠️  No 'e2e_latency_us' column in {csv_path}")
                        continue

                    # The benchmark's immediate source job (ID 0) is not phase-aligned.
                    # chain_start_id is propagated with the accumulated-chain metadata.
                    if 'chain_start_id' in df.columns:
                        df = df[df['chain_start_id'] != 0]

                    if df.empty:
                        print(f"⚠️  No aligned E2E samples in {csv_path}")
                        continue

                    # Max 값 추출 및 ms 변환
                    max_latency_us = df['e2e_latency_us'].max()
                    max_latency_ms = max_latency_us / 1000.0

                    chain_max_values[chain_id].append(max_latency_ms)

                except Exception as e:
                    print(f"❌ Error reading {csv_path}: {e}")
                    continue

        # 결과 요약
        for chain_id in sorted(chain_max_values.keys()):
            count = len(chain_max_values[chain_id])
            chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")
            print(f"   {chain_name}: {count} max values collected")

        return dict(chain_max_values)

    def calculate_statistics(self):
        """
        Calculate mean, std, and max for each chain × scenario combination

        Populates self.stats dictionary
        """
        print("\n📊 Calculating statistics...")

        for chain_id in sorted(self.data.keys()):
            chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")
            print(f"\n{chain_name} (Chain {chain_id}):")

            for scenario_name in self.scenario_names:
                if scenario_name not in self.data[chain_id]:
                    print(f"  ⚠️  No data for {scenario_name}")
                    continue

                max_values = self.data[chain_id][scenario_name]

                if len(max_values) == 0:
                    print(f"  ⚠️  Empty data for {scenario_name}")
                    continue

                mean = np.mean(max_values)
                std = np.std(max_values)
                max_val = np.max(max_values)

                self.stats[chain_id][scenario_name] = {
                    'mean': mean,
                    'std': std,
                    'max': max_val,
                    'count': len(max_values)
                }

                print(f"  {scenario_name:12s}: μ={mean:7.2f}ms ± {std:6.2f}ms, max={max_val:7.2f}ms (n={len(max_values)})")

    def calculate_y_axis_range(self, chain_id):
        """
        Calculate y-axis range with FIXED tick count
        - Chain 1, 2: 8 ticks (7 intervals)
        - Chain 3, 4, 5: 6 ticks (5 intervals)
        - y_min is at least 1 tick below the minimum data value

        Args:
            chain_id: Chain ID

        Returns:
            (y_min, y_max, tick_spacing)
        """
        # Chain-specific configuration: (tick_spacing, num_ticks)
        chain_config = {
            1: (5.0, 9),  # 5ms spacing, 8 ticks
            2: (5.0, 9),  # 5ms spacing, 8 ticks
            3: (3.0, 6),  # 3ms spacing, 6 ticks
            4: (3.0, 6),  # 3ms spacing, 6 ticks
            5: (3.0, 7),  # 5ms spacing, 6 ticks
        }

        tick_spacing, num_ticks = chain_config.get(chain_id, (5.0, 8))

        # 모든 시나리오의 max 값 수집
        all_values = []
        for scenario_name in self.scenario_names:
            if scenario_name in self.data[chain_id]:
                all_values.extend(self.data[chain_id][scenario_name])

        if not all_values:
            return 0, 100, tick_spacing

        # Global min/max 계산
        global_min = np.min(all_values)
        global_max = np.max(all_values)

        # Start y_min from tick boundary BELOW global_min
        # Always ensure y_min is at least 1 full tick below the minimum data value
        y_min = np.floor((global_min - tick_spacing) / tick_spacing) * tick_spacing

        # Calculate y_max based on FIXED tick count
        # num_ticks includes both endpoints, so (num_ticks - 1) intervals
        y_max = y_min + (num_ticks - 1) * tick_spacing

        return y_min, y_max, tick_spacing

    def plot_comparison_boxplot(self, chain_id):
        """
        Generate comparison box plot for a single chain

        Args:
            chain_id: Chain ID (1-5)
        """
        chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")

        print(f"\n📈 Generating box plot for {chain_name}...")

        # 데이터 수집
        data_list = []
        stats_list = []
        labels = []

        for scenario_name in self.scenario_names:
            if scenario_name in self.data[chain_id] and scenario_name in self.stats[chain_id]:
                data_list.append(self.data[chain_id][scenario_name])
                stats_list.append(self.stats[chain_id][scenario_name])
                labels.append(scenario_name)

        if len(data_list) == 0:
            print(f"  ❌ No data available for {chain_name}")
            return

        # Figure 생성
        fig, ax = plt.subplots(figsize=(10, 6))

        # Box plot 생성
        positions = list(range(1, len(data_list) + 1))
        bp = ax.boxplot(data_list, positions=positions, labels=labels, patch_artist=True)

        # 색상 적용 (비교 개수에 따라 자동 선택)
        colors = ['#1f77b4', '#ff7f0e', '#2ca02c']  # Blue, Orange, Green
        for patch, color in zip(bp['boxes'], colors[:len(data_list)]):
            patch.set_facecolor(color)
            patch.set_alpha(0.6)

        # Y축 범위 설정
        y_min, y_max, tick_spacing = self.calculate_y_axis_range(chain_id)
        ax.set_ylim(y_min, y_max)
        ax.set_yticks(np.arange(y_min, y_max + tick_spacing, tick_spacing))

        # Mean, Std, Max 주석 추가 (3줄)
        for i, (pos, data, stats) in enumerate(zip(positions, data_list, stats_list)):
            # 최대값 위에 텍스트 배치
            y_pos = np.max(data) + (y_max - y_min) * 0.02
            text = f"μ={stats['mean']:.2f}ms\nσ={stats['std']:.2f}ms\nmax={stats['max']:.2f}ms"
            ax.text(pos, y_pos, text, ha='center', va='bottom', fontsize=9, fontweight='bold')

        # 레이블 및 제목
        ax.set_ylabel('Maximum Data Age (ms)', fontweight='bold', fontsize=12)
        ax.set_xlabel('Scenario', fontweight='bold', fontsize=12)
        ax.set_title(f'Chain {chain_id} - Data Age Comparison Across Scenarios',
                     fontweight='bold', fontsize=14)
        ax.grid(axis='y', alpha=0.3)

        plt.tight_layout()

        # 저장
        plot_path = os.path.join(self.output_dir, f"comparison_boxplot_chain_{chain_id}.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"  ✅ Saved: {plot_path}")
        plt.close()

    def export_statistics_csv(self):
        """
        Export statistics to CSV file

        Output: output_dir/comparison_stats.csv
        """
        print("\n💾 Exporting statistics to CSV...")

        rows = []

        for chain_id in sorted(self.stats.keys()):
            chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")

            for scenario_name in self.scenario_names:
                if scenario_name not in self.stats[chain_id]:
                    continue

                stats = self.stats[chain_id][scenario_name]
                row = {
                    'chain_id': chain_id,
                    'chain_name': chain_name,
                    'scenario': scenario_name,
                    'mean_max_ms': round(stats['mean'], 2),
                    'std_max_ms': round(stats['std'], 2),
                    'max_ms': round(stats['max'], 2)
                }
                rows.append(row)

        if rows:
            df = pd.DataFrame(rows)
            csv_path = os.path.join(self.output_dir, "comparison_stats.csv")
            df.to_csv(csv_path, index=False)
            print(f"✅ Statistics saved: {csv_path}")

            # 콘솔 출력
            print("\n📋 Comparison Statistics:")
            print(df.to_string(index=False))
        else:
            print("⚠️  No statistics to export")

    def run_analysis(self):
        """
        Run complete analysis workflow
        """
        print("=" * 80)
        print("🚀 Chain Data Age Comparison Analysis")
        print("=" * 80)

        # 1. 데이터 로드
        for exp_dir, scenario_name in zip(self.exp_dirs, self.scenario_names):
            chain_max_values = self.load_max_values(exp_dir, scenario_name)

            # 데이터 저장
            for chain_id, max_values in chain_max_values.items():
                self.data[chain_id][scenario_name] = max_values

        # 2. 통계 계산
        self.calculate_statistics()

        # 3. 그래프 생성
        print("\n" + "=" * 80)
        print("📊 Generating comparison plots...")
        print("=" * 80)

        for chain_id in sorted(self.data.keys()):
            self.plot_comparison_boxplot(chain_id)

        # 4. CSV 내보내기
        print("\n" + "=" * 80)
        self.export_statistics_csv()

        # 5. 완료 메시지
        print("\n" + "=" * 80)
        print(f"✅ Analysis complete!")
        print(f"📁 Results saved to: {self.output_dir}/")
        print("=" * 80)


def main():
    """Main 함수"""

    if len(sys.argv) < 3 or len(sys.argv) > 4:
        print("Usage: python chain_comparison_analysis.py <exp1_dir> <exp2_dir> [exp3_dir]")
        print()
        print("Arguments:")
        print("  exp1_dir: vanilla/no-hook experiment folder")
        print("  exp2_dir: legacy OCI startContainer-hook experiment folder")
        print("  exp3_dir: proposed LD_PRELOAD experiment folder (optional)")
        print()
        print("Examples:")
        print("  # 3개 시나리오 비교")
        print("  python chain_comparison_analysis.py \\")
        print("      experiments/experiment_<timestamp>_vanilla \\")
        print("      experiments/experiment_<timestamp>_oci-hook \\")
        print("      experiments/experiment_<timestamp>_proposed")
        print()
        print("  # 2개 시나리오 비교 (proposed 없을 때)")
        print("  python chain_comparison_analysis.py \\")
        print("      experiments/experiment_<timestamp>_vanilla \\")
        print("      experiments/experiment_<timestamp>_oci-hook")
        sys.exit(1)

    # 인자 파싱
    exp_dirs = [
        os.path.abspath(sys.argv[1]),  # vanilla
        os.path.abspath(sys.argv[2]),  # OCI startContainer hook
    ]

    scenario_names = ['Vanilla', 'Container-hook']

    # exp3_dir 처리 (선택사항)
    if len(sys.argv) == 4:
        exp_dirs.append(os.path.abspath(sys.argv[3]))  # proposed sleep hook
        scenario_names.append('Proposed')

    output_dir = 'data/chain_comparison'

    # 디렉토리 존재 확인
    for i, exp_dir in enumerate(exp_dirs):
        if not os.path.exists(exp_dir):
            print(f"❌ Error: Directory not found: {exp_dir}")
            print(f"   (Scenario: {scenario_names[i]})")
            sys.exit(1)

    # 분석 실행
    analyzer = ChainComparisonAnalyzer(exp_dirs, scenario_names, output_dir)
    analyzer.run_analysis()


if __name__ == "__main__":
    main()
