#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Chain별 E2E Latency Percentile 분석 스크립트

사용법:
    python chain_percentile_analysis.py [experiments_dir]

    experiments_dir: 실험 폴더 경로 (기본값: ../../experiments)

예시:
    python chain_percentile_analysis.py                    # 기본 경로 사용
    python chain_percentile_analysis.py ../../experiments  # 특정 경로

출력:
    - 각 시나리오별 chain 통계를 CSV로 생성
    - 전체 시나리오 비교 그래프 생성
    - 콘솔에 상세 통계 출력
"""

import os
import sys
import glob
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
import seaborn as sns
from pathlib import Path
from collections import defaultdict

# Matplotlib 한글 폰트 설정
plt.rcParams['font.family'] = 'DejaVu Sans'
plt.rcParams['axes.unicode_minus'] = False


class ChainPercentileAnalyzer:
    """Chain별 E2E Latency Percentile 분석기"""

    def __init__(self, experiments_dir, output_dir="data/chain_analysis"):
        """
        Args:
            experiments_dir: 실험 폴더 경로
            output_dir: 출력 폴더 경로
        """
        self.experiments_dir = experiments_dir
        self.output_dir = output_dir
        self.results = defaultdict(lambda: defaultdict(list))  # {chain_id: {scenario: [latencies]}}
        self.percentile_stats = {}  # {scenario: {chain_id: {percentiles}}}

        # 출력 디렉토리 생성
        Path(output_dir).mkdir(parents=True, exist_ok=True)

    def load_e2e_data(self, scenario_path):
        """
        시나리오의 모든 e2e 로그 파일 로드

        Args:
            scenario_path: 시나리오 폴더 경로

        Returns:
            {chain_id: DataFrame}
        """
        e2e_files = glob.glob(f"{scenario_path}/e2e_chain_*.csv")
        scenario_data = {}

        for file_path in sorted(e2e_files):
            try:
                # 파일명에서 chain_id 추출 (e2e_chain_1.csv -> 1)
                chain_id = int(os.path.basename(file_path).replace('e2e_chain_', '').replace('.csv', ''))

                # CSV 로드
                df = pd.read_csv(file_path)

                # e2e_latency_us 컬럼이 있는지 확인
                if 'e2e_latency_us' in df.columns:
                    scenario_data[chain_id] = df
                else:
                    print(f"⚠️  {file_path}: 'e2e_latency_us' 컬럼 없음")

            except Exception as e:
                print(f"❌ {file_path} 로드 실패: {e}")

        return scenario_data

    def calculate_percentiles(self, latencies, percentiles=[50, 95, 99, 99.9]):
        """
        Percentile 계산

        Args:
            latencies: latency 값 list/array
            percentiles: 계산할 percentile list

        Returns:
            {percentile: value}
        """
        results = {}
        for p in percentiles:
            # percentile 이름에서 점을 언더스코어로 변환
            key = f"p{str(p).replace('.', '_')}"
            results[key] = np.percentile(latencies, p)
        return results

    def analyze_scenario(self, scenario_name, scenario_path):
        """
        단일 시나리오 분석

        Args:
            scenario_name: 시나리오 이름
            scenario_path: 시나리오 폴더 경로
        """
        print(f"\n{'='*70}")
        print(f"📊 분석 중: {scenario_name}")
        print(f"{'='*70}")

        # E2E 데이터 로드
        scenario_data = self.load_e2e_data(scenario_path)

        if not scenario_data:
            print(f"⚠️  {scenario_name}에 E2E 데이터가 없습니다.")
            return False

        # Chain별 통계 계산
        scenario_stats = {}

        for chain_id in sorted(scenario_data.keys()):
            df = scenario_data[chain_id]
            latencies = df['e2e_latency_us'].values

            # 기본 통계
            stats = {
                'chain_id': chain_id,
                'count': len(latencies),
                'mean': np.mean(latencies),
                'std': np.std(latencies),
                'min': np.min(latencies),
                'max': np.max(latencies),
            }

            # Percentile 계산
            percentiles = self.calculate_percentiles(latencies, [50, 95, 99, 99.9])
            stats.update(percentiles)

            scenario_stats[chain_id] = stats
            self.results[chain_id][scenario_name] = latencies

            # 콘솔 출력
            self._print_chain_stats(scenario_name, chain_id, stats, latencies)

        self.percentile_stats[scenario_name] = scenario_stats
        return True

    def _print_chain_stats(self, scenario_name, chain_id, stats, latencies=None):
        """Chain 통계를 콘솔에 출력"""
        chain_names = {
            1: "LiDAR Chain",
            2: "CAN Chain",
            3: "SFM Chain",
            4: "Lane Chain",
            5: "Detection Chain"
        }

        chain_name = chain_names.get(chain_id, f"Chain {chain_id}")

        print(f"\n🔗 {chain_name} (Chain {chain_id}):")
        print(f"   Samples: {stats['count']:>6} | "
              f"Mean: {stats['mean']:>8.2f}μs | "
              f"Std: {stats['std']:>8.2f}μs")
        print(f"   Min: {stats['min']:>8.2f}μs | "
              f"Max: {stats['max']:>8.2f}μs")
        print(f"   P50:  {stats['p50']:>8.2f}μs | "
              f"P95:  {stats['p95']:>8.2f}μs | "
              f"P99:  {stats['p99']:>8.2f}μs | "
              f"P99.9: {stats['p99_9']:>8.2f}μs")

    def export_percentile_csv(self):
        """모든 시나리오의 percentile 통계를 CSV로 내보내기"""

        all_rows = []

        for scenario_name in sorted(self.percentile_stats.keys()):
            scenario_stats = self.percentile_stats[scenario_name]

            for chain_id in sorted(scenario_stats.keys()):
                stats = scenario_stats[chain_id]
                row = {
                    'scenario': scenario_name,
                    'chain_id': chain_id,
                    'count': stats['count'],
                    'mean_us': round(stats['mean'], 2),
                    'std_us': round(stats['std'], 2),
                    'min_us': round(stats['min'], 2),
                    'max_us': round(stats['max'], 2),
                    'p50_us': round(stats['p50'], 2),
                    'p95_us': round(stats['p95'], 2),
                    'p99_us': round(stats['p99'], 2),
                    'p99_9_us': round(stats['p99_9'], 2),
                }
                all_rows.append(row)

        if all_rows:
            df = pd.DataFrame(all_rows)
            csv_path = os.path.join(self.output_dir, "chain_percentile_stats.csv")
            df.to_csv(csv_path, index=False)
            print(f"\n✅ Percentile 통계 저장: {csv_path}")

            # 콘솔에도 출력
            print("\n📋 Chain Percentile Statistics (모든 시나리오):")
            print(df.to_string(index=False))

        return all_rows

    def plot_percentile_comparison(self):
        """Chain별 percentile 분포 - 각 chain마다 percentile 비교"""

        scenarios = sorted(self.percentile_stats.keys())
        chain_ids = sorted(set(cid for scenario_stats in self.percentile_stats.values()
                              for cid in scenario_stats.keys()))

        if not scenarios or not chain_ids:
            print("⚠️  그래프를 그릴 데이터가 없습니다.")
            return

        chain_names = {
            1: "LiDAR", 2: "CAN", 3: "SFM", 4: "Lane", 5: "Detection"
        }

        # Chain별 subplot - 각 chain에서 percentile 분포 비교
        fig, axes = plt.subplots(1, len(chain_ids), figsize=(5 * len(chain_ids), 6))

        if len(chain_ids) == 1:
            axes = [axes]

        fig.suptitle('E2E Latency Percentile Distribution by Chain (All Scenarios)',
                     fontsize=16, fontweight='bold')

        percentiles_to_plot = [('p99', 'P99'), ('p99_9', 'P99.9'), ('max', 'Max')]
        colors = ['#1f77b4', '#ff7f0e', '#d62728']  # Blue, Orange, Red

        for ax, chain_id in zip(axes, chain_ids):
            chain_name = chain_names.get(chain_id, f'Chain {chain_id}')

            x = np.arange(len(scenarios))
            width = 0.25

            for p_idx, (percentile_key, percentile_label) in enumerate(percentiles_to_plot):
                values = []
                for scenario in scenarios:
                    if chain_id in self.percentile_stats[scenario]:
                        if percentile_key == 'max':
                            values.append(self.percentile_stats[scenario][chain_id]['max'])
                        else:
                            values.append(self.percentile_stats[scenario][chain_id][percentile_key])
                    else:
                        values.append(0)

                ax.bar(x + p_idx * width, values, width, label=percentile_label,
                       color=colors[p_idx], alpha=0.8)

            ax.set_xlabel('Scenario', fontweight='bold')
            ax.set_ylabel('Latency (μs)', fontweight='bold')
            ax.set_title(chain_name, fontweight='bold', fontsize=12)
            ax.set_xticks(x + width)
            ax.set_xticklabels([s.replace('scenario1_', '') for s in scenarios],
                               rotation=45, ha='right')
            ax.legend(fontsize=10)
            ax.grid(axis='y', alpha=0.3)

        plt.tight_layout()

        # 저장
        plot_path = os.path.join(self.output_dir, "chain_percentile_comparison.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"✅ Chain별 Percentile 비교 그래프 저장: {plot_path}")
        plt.close()

    def plot_distribution_by_chain(self):
        """Chain별 latency 분포 - Violin plot으로 시나리오별 분포 비교"""

        scenarios = sorted(self.percentile_stats.keys())
        chain_ids = sorted(self.results.keys())

        if not chain_ids:
            print("⚠️  분포 그래프를 그릴 데이터가 없습니다.")
            return

        chain_names = {
            1: "LiDAR", 2: "CAN", 3: "SFM", 4: "Lane", 5: "Detection"
        }

        # Chain별 subplot - Violin plot으로 분포 표시
        fig, axes = plt.subplots(1, len(chain_ids), figsize=(6 * len(chain_ids), 6))

        if len(chain_ids) == 1:
            axes = [axes]

        fig.suptitle('E2E Latency Distribution by Chain (Violin Plot)', fontsize=16, fontweight='bold')

        for ax, chain_id in zip(axes, chain_ids):
            chain_name = chain_names.get(chain_id, f'Chain {chain_id}')

            # 각 시나리오의 데이터를 수집
            data_to_plot = []
            scenario_labels = []

            for scenario in scenarios:
                if scenario in self.results[chain_id]:
                    latencies = self.results[chain_id][scenario]
                    data_to_plot.append(latencies)
                    scenario_labels.append(scenario.replace('scenario1_', ''))

            # Violin plot
            parts = ax.violinplot(data_to_plot, positions=np.arange(len(data_to_plot)),
                                   showmeans=True, showmedians=True)

            # 색상 적용
            for pc in parts['bodies']:
                pc.set_facecolor('#8dd3c7')
                pc.set_alpha(0.7)

            ax.set_xlabel('Scenario', fontweight='bold')
            ax.set_ylabel('Latency (μs)', fontweight='bold')
            ax.set_title(chain_name, fontweight='bold')
            ax.set_xticks(np.arange(len(scenario_labels)))
            ax.set_xticklabels(scenario_labels, rotation=45, ha='right')
            ax.grid(axis='y', alpha=0.3)

        plt.tight_layout()

        # 저장
        plot_path = os.path.join(self.output_dir, "chain_distribution_violin.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"✅ Violin 분포 그래프 저장: {plot_path}")
        plt.close()

        # Box plot으로도 저장
        fig, axes = plt.subplots(1, len(chain_ids), figsize=(6 * len(chain_ids), 6))

        if len(chain_ids) == 1:
            axes = [axes]

        fig.suptitle('E2E Latency Distribution by Chain (Box Plot)', fontsize=16, fontweight='bold')

        for ax, chain_id in zip(axes, chain_ids):
            chain_name = chain_names.get(chain_id, f'Chain {chain_id}')

            # 각 시나리오의 데이터를 수집
            data_to_plot = []
            scenario_labels = []

            for scenario in scenarios:
                if scenario in self.results[chain_id]:
                    latencies = self.results[chain_id][scenario]
                    data_to_plot.append(latencies)
                    scenario_labels.append(scenario.replace('scenario1_', ''))

            # Box plot
            bp = ax.boxplot(data_to_plot, labels=scenario_labels, patch_artist=True)

            # 색상 적용
            for patch in bp['boxes']:
                patch.set_facecolor('#fee5d9')
                patch.set_alpha(0.7)

            ax.set_xlabel('Scenario', fontweight='bold')
            ax.set_ylabel('Latency (μs)', fontweight='bold')
            ax.set_title(chain_name, fontweight='bold')
            plt.setp(ax.xaxis.get_majorticklabels(), rotation=45, ha='right')
            ax.grid(axis='y', alpha=0.3)

        plt.tight_layout()

        # 저장
        plot_path = os.path.join(self.output_dir, "chain_distribution_box.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"✅ Box 분포 그래프 저장: {plot_path}")
        plt.close()

    def plot_percentile_trend(self):
        """시나리오별 percentile 추이 - percentile별 별도 그래프"""

        scenarios = sorted(self.percentile_stats.keys())
        chain_ids = sorted(set(cid for scenario_stats in self.percentile_stats.values()
                              for cid in scenario_stats.keys()))

        if not scenarios or not chain_ids:
            return

        chain_names = {
            1: "LiDAR", 2: "CAN", 3: "SFM", 4: "Lane", 5: "Detection"
        }

        # 각 percentile별로 별도의 그래프 생성
        percentiles_info = [
            ('p99', 'P99', 'o'),
            ('p99_9', 'P99.9', 's'),
            ('max', 'Maximum', '^')
        ]

        fig, axes = plt.subplots(len(percentiles_info), 1, figsize=(14, 4 * len(percentiles_info)))
        fig.suptitle('Percentile Trend Across Scenarios by Chain', fontsize=16, fontweight='bold')

        for ax, (percentile_key, percentile_label, marker) in zip(axes, percentiles_info):
            # 시나리오별 데이터 준비
            x = np.arange(len(scenarios))
            width = 0.15

            for chain_idx, chain_id in enumerate(chain_ids):
                values = []
                for scenario in scenarios:
                    if chain_id in self.percentile_stats[scenario]:
                        if percentile_key == 'max':
                            values.append(self.percentile_stats[scenario][chain_id]['max'])
                        else:
                            values.append(self.percentile_stats[scenario][chain_id][percentile_key])
                    else:
                        values.append(None)

                chain_name = chain_names.get(chain_id, f'Chain {chain_id}')
                ax.plot(x, values, marker=marker, label=chain_name, linewidth=2.5, markersize=8)

            ax.set_xlabel('Scenario', fontweight='bold')
            ax.set_ylabel('Latency (μs)', fontweight='bold')
            ax.set_title(f'{percentile_label} - Trend by Chain', fontweight='bold')
            ax.set_xticks(x)
            ax.set_xticklabels(scenarios, rotation=45, ha='right')
            ax.legend(fontsize=11, loc='best')
            ax.grid(alpha=0.3)

        plt.tight_layout()

        # 저장
        plot_path = os.path.join(self.output_dir, "percentile_trend.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"✅ Percentile 추이 그래프 저장: {plot_path}")
        plt.close()

    def generate_summary_report(self):
        """종합 요약 리포트"""

        report_path = os.path.join(self.output_dir, "chain_analysis_report.txt")

        with open(report_path, 'w') as f:
            f.write("=" * 80 + "\n")
            f.write("CHAIN E2E LATENCY PERCENTILE ANALYSIS REPORT\n")
            f.write("=" * 80 + "\n\n")

            # 전체 요약
            f.write("EXECUTIVE SUMMARY\n")
            f.write("-" * 80 + "\n")

            scenarios = sorted(self.percentile_stats.keys())
            chain_ids = sorted(set(cid for scenario_stats in self.percentile_stats.values()
                                  for cid in scenario_stats.keys()))

            f.write(f"Total Scenarios: {len(scenarios)}\n")
            f.write(f"Chains Analyzed: {len(chain_ids)}\n")
            f.write(f"Scenario Names: {', '.join(scenarios)}\n\n")

            # Chain별 상세 정보
            for chain_id in sorted(chain_ids):
                chain_names = {1: "LiDAR", 2: "CAN", 3: "SFM", 4: "Lane", 5: "Detection"}
                chain_name = chain_names.get(chain_id, f"Chain {chain_id}")

                f.write("=" * 80 + "\n")
                f.write(f"Chain {chain_id}: {chain_name}\n")
                f.write("=" * 80 + "\n\n")

                for scenario in scenarios:
                    if chain_id in self.percentile_stats[scenario]:
                        stats = self.percentile_stats[scenario][chain_id]
                        f.write(f"Scenario: {scenario}\n")
                        f.write(f"  Samples: {stats['count']}\n")
                        f.write(f"  Mean: {stats['mean']:.2f}μs ± {stats['std']:.2f}μs\n")
                        f.write(f"  Range: {stats['min']:.2f}μs ~ {stats['max']:.2f}μs\n")
                        f.write(f"  P50:   {stats['p50']:.2f}μs\n")
                        f.write(f"  P95:   {stats['p95']:.2f}μs\n")
                        f.write(f"  P99:   {stats['p99']:.2f}μs\n")
                        f.write(f"  P99.9: {stats['p99_9']:.2f}μs\n\n")

        print(f"✅ 분석 리포트 저장: {report_path}")

    def run_analysis(self):
        """전체 분석 실행"""

        # 실험 폴더 찾기
        scenario_dirs = sorted(glob.glob(f"{self.experiments_dir}/scenario*"))

        if not scenario_dirs:
            print(f"❌ {self.experiments_dir}에 scenario 폴더가 없습니다.")
            return False

        print("🚀 Chain E2E Latency Percentile 분석 시작...\n")
        print(f"📁 실험 폴더: {self.experiments_dir}")
        print(f"📊 출력 폴더: {self.output_dir}")

        analyzed_count = 0

        for scenario_dir in scenario_dirs:
            scenario_name = os.path.basename(scenario_dir)

            if self.analyze_scenario(scenario_name, scenario_dir):
                analyzed_count += 1

        if analyzed_count == 0:
            print("\n⚠️  분석할 데이터가 없습니다.")
            return False

        # 통계 내보내기
        print("\n" + "=" * 70)
        print("📊 통계 및 그래프 생성 중...")
        print("=" * 70)

        self.export_percentile_csv()
        self.plot_percentile_comparison()
        self.plot_distribution_by_chain()
        self.plot_percentile_trend()
        self.generate_summary_report()

        print(f"\n✅ 분석 완료! ({analyzed_count}개 시나리오 분석)")
        print(f"📁 결과: {self.output_dir}/")

        return True


def main():
    """Main 함수"""

    # 경로 설정
    if len(sys.argv) > 1:
        experiments_dir = sys.argv[1]
    else:
        # 기본 경로 (이 스크립트 기준 상대 경로)
        script_dir = os.path.dirname(os.path.abspath(__file__))
        experiments_dir = os.path.join(script_dir, "../../experiments")

    # 경로 정규화
    experiments_dir = os.path.abspath(experiments_dir)

    if not os.path.exists(experiments_dir):
        print(f"❌ 오류: 실험 폴더를 찾을 수 없습니다: {experiments_dir}")
        sys.exit(1)

    # 분석 실행
    analyzer = ChainPercentileAnalyzer(experiments_dir)

    if analyzer.run_analysis():
        sys.exit(0)
    else:
        sys.exit(1)


if __name__ == "__main__":
    main()
