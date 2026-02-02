#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
=============================================================================
Five Scenario Comparison Analysis Script
=============================================================================

목적:
    5개 실험 시나리오의 Data Age (E2E Latency) 성능을 비교 분석
    - Vanilla K3s (Baseline)
    - Phase 0 + StartContainer Hook
    - Phase 0 + Proposed
    - Optimized Phase + StartContainer Hook
    - Optimized Phase + Proposed

주요 기능:
    1. 각 Chain별 Box Plot 생성 (3개 구역으로 구분)
       - Baseline | Phase 0 | Optimized Phase
    2. 통계량 계산 및 시각화 (평균, 표준편차, 최댓값)
    3. CSV 및 텍스트 형식의 통계 테이블 생성

그래프 특징:
    - Color: Vanilla(파란색), StartContainer(초록색), Proposed(빨간색)
    - 3개 구역을 세로선으로 구분
    - Zone labels (Baseline, Phase 0, Optimized Phase)를 하단에 표시
    - Color legend를 그래프 상단 외부에 배치

입력:
    - 5개의 실험 디렉토리 (각각 scenario1_run_N/ 포함)
    - 각 run 디렉토리에 e2e_chain_{1-5}.csv 파일 필요

출력:
    - data/five_scenario_comparison/chain_N_five_scenario.png (N=1-5)
    - data/five_scenario_comparison/statistics_table.csv
    - data/five_scenario_comparison/statistics_table.txt

사용법:
    python five_scenario_comparison.py <vanilla_dir> <phase0_start_dir> <phase0_proposed_dir> <opt_start_dir> <opt_proposed_dir>

예시:
    python five_scenario_comparison.py \
        experiments/vanilla \
        experiments/phase0_start \
        experiments/phase0_proposed \
        experiments/opt_start \
        experiments/opt_proposed

=============================================================================
"""

import os
import sys
import glob
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle
from pathlib import Path
from collections import defaultdict

# Matplotlib 설정
plt.rcParams['font.family'] = 'DejaVu Sans'
plt.rcParams['axes.unicode_minus'] = False


class FiveScenarioAnalyzer:
    """5개 시나리오 Box Plot 비교 분석기"""

    def __init__(self, exp_dirs, output_dir="data/five_scenario_comparison"):
        """
        Args:
            exp_dirs: List of 5 experiment folder paths
                [vanilla, phase0_start, phase0_proposed, opt_start, opt_proposed]
            output_dir: Output directory path
        """
        self.exp_dirs = exp_dirs
        self.output_dir = output_dir

        # Scenario names (full)
        self.scenario_names = [
            'Vanilla-K3s',
            'Phase 0 + StartContainer',
            'Phase 0 + Proposed',
            'Optimized + StartContainer',
            'Optimized + Proposed'
        ]

        # Short names for x-axis labels
        self.short_names = [
            'Vanilla-K3s',
            'StartContainer',
            'Proposed',
            'StartContainer',
            'Proposed'
        ]

        # Color mapping (3 colors for 3 methods)
        self.colors = [
            '#1f77b4',  # Blue (Vanilla)
            '#2ca02c',  # Green (StartContainer)
            '#2ca02c',  # Green (Proposed)
            '#d62728',  # Red (StartContainer)
            '#d62728'   # Red (Proposed)
        ]

        # Data storage
        self.data = defaultdict(dict)  # {chain_id: {scenario_name: [max values in ms]}}
        self.stats = defaultdict(dict)  # {chain_id: {scenario_name: {'mean': X, 'std': Y, 'max': Z}}}

        # Chain names
        self.chain_names = {
            1: "LiDAR",
            2: "CAN",
            3: "SFM",
            4: "Lane",
            5: "Detection"
        }

        # Create output directory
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

        # Find scenario1_run_N directories
        run_dirs = sorted(glob.glob(f"{exp_dir}/scenario1_run_*"))

        if not run_dirs:
            print(f"⚠️  No scenario runs found in {exp_dir}")
            return {}

        print(f"   Found {len(run_dirs)} runs")

        # Collect max values per chain
        chain_max_values = defaultdict(list)

        for run_dir in run_dirs:
            # Read each chain's e2e CSV file
            for chain_id in range(1, 6):  # Chain 1-5
                csv_path = os.path.join(run_dir, f"e2e_chain_{chain_id}.csv")

                if not os.path.exists(csv_path):
                    continue

                try:
                    df = pd.read_csv(csv_path)

                    if 'e2e_latency_us' not in df.columns:
                        continue

                    # Extract max value and convert to ms
                    max_latency_us = df['e2e_latency_us'].max()
                    max_latency_ms = max_latency_us / 1000.0

                    chain_max_values[chain_id].append(max_latency_ms)

                except Exception as e:
                    print(f"❌ Error reading {csv_path}: {e}")
                    continue

        # Summary
        for chain_id in sorted(chain_max_values.keys()):
            count = len(chain_max_values[chain_id])
            chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")
            print(f"   {chain_name}: {count} max values collected")

        return dict(chain_max_values)

    def calculate_statistics(self):
        """
        Calculate mean, std, and max for each chain × scenario combination
        """
        print("\n📊 Calculating statistics...")

        for chain_id in sorted(self.data.keys()):
            chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")
            print(f"\n{chain_name} (Chain {chain_id}):")

            for scenario_name in self.scenario_names:
                if scenario_name not in self.data[chain_id]:
                    continue

                max_values = self.data[chain_id][scenario_name]

                if len(max_values) == 0:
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

                print(f"  {scenario_name:30s}: μ={mean:7.2f}ms ± {std:6.2f}ms, max={max_val:7.2f}ms (n={len(max_values)})")

    def plot_boxplot_comparison(self, chain_id):
        """
        Generate box plot comparison for a single chain with 3 horizontal zones

        Args:
            chain_id: Chain ID (1-5)
        """
        chain_name = self.chain_names.get(chain_id, f"Chain {chain_id}")
        print(f"\n📈 Generating box plot for {chain_name}...")

        # Collect data and stats
        data_list = []
        stats_list = []
        labels = []

        for scenario_name in self.scenario_names:
            if scenario_name in self.data[chain_id] and scenario_name in self.stats[chain_id]:
                data_list.append(self.data[chain_id][scenario_name])
                stats_list.append(self.stats[chain_id][scenario_name])
                # Use short names
                idx = self.scenario_names.index(scenario_name)
                labels.append(self.short_names[idx])

        if len(data_list) == 0:
            print(f"  ❌ No data available for {chain_name}")
            return

        # Create figure
        fig, ax = plt.subplots(figsize=(14, 6))

        # Box plot positions
        positions = list(range(1, len(data_list) + 1))
        bp = ax.boxplot(data_list, positions=positions, labels=labels, patch_artist=True)

        # Apply colors
        for patch, color in zip(bp['boxes'], self.colors[:len(data_list)]):
            patch.set_facecolor(color)
            patch.set_alpha(0.6)

        # Y-axis range (use same logic as chain_comparison_analysis.py)
        y_min, y_max, tick_spacing = self.calculate_y_axis_range(chain_id)
        ax.set_ylim(y_min, y_max)
        ax.set_yticks(np.arange(y_min, y_max + tick_spacing, tick_spacing))

        # Add statistics annotations (mean, std, max)
        for i, (pos, data, stats) in enumerate(zip(positions, data_list, stats_list)):
            y_pos = np.max(data) + (y_max - y_min) * 0.02
            text = f"μ={stats['mean']:.2f}ms\nσ={stats['std']:.2f}ms\nmax={stats['max']:.2f}ms"
            ax.text(pos, y_pos, text, ha='center', va='bottom', fontsize=9, fontweight='bold')

        # Add vertical dividers (3 zones: Baseline | Phase 0 | Optimized)
        # Zone 1: position 1 (Vanilla)
        # Zone 2: positions 2-3 (Phase 0)
        # Zone 3: positions 4-5 (Optimized)
        zone_boundaries = [1.5, 3.5]  # Dividers between zones

        for boundary in zone_boundaries:
            ax.axvline(x=boundary, color='black', linewidth=2, linestyle='-', alpha=0.7)

        # Zone labels at the BOTTOM (below x-axis)
        zone_labels = ['Baseline', 'Phase 0', 'Heuristic-based Phase']
        zone_centers = [1, 2.5, 4.5]  # Center of each zone
        y_label_pos = y_min - (y_max - y_min) * 0.12

        for center, label in zip(zone_centers, zone_labels):
            ax.text(center, y_label_pos, label, ha='center', va='center',
                   fontsize=12, fontweight='bold',
                   bbox=dict(boxstyle='round,pad=0.5', facecolor='lightgray', alpha=0.7))

        # Labels (no x-label "Scenario")
        ax.set_ylabel('Maximum Data Age (ms)', fontweight='bold', fontsize=12)
        ax.grid(axis='y', alpha=0.3)

        # Adjust x-axis limits to add padding
        ax.set_xlim(0.5, len(data_list) + 0.5)

        # Add title FIRST (so it appears at the top)
        ax.set_title(f'Chain {chain_id} ({chain_name}) - Five Scenario Comparison',
                    fontweight='bold', fontsize=14, pad=30)  # Add padding for legend

        # Add color legend BELOW the title (above the plot area)
        from matplotlib.patches import Patch
        legend_elements = [
            Patch(facecolor='#1f77b4', alpha=0.6, label='Vanilla K3s'),
            Patch(facecolor='#2ca02c', alpha=0.6, label='StartContainer Hook'),
            Patch(facecolor='#d62728', alpha=0.6, label='Proposed')
        ]
        # Position legend below the title
        # ax.legend(handles=legend_elements, loc='upper left',
        #          bbox_to_anchor=(0, 1.05), ncol=3, fontsize=10,
        #          framealpha=0.9, borderaxespad=0)

        plt.tight_layout()

        # Save
        plot_path = os.path.join(self.output_dir, f"chain_{chain_id}_five_scenario.png")
        plt.savefig(plot_path, dpi=300, bbox_inches='tight')
        print(f"  ✅ Saved: {plot_path}")
        plt.close()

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
            5: (3.0, 6),  # 3ms spacing, 6 ticks
        }

        tick_spacing, num_ticks = chain_config.get(chain_id, (5.0, 8))

        # Collect all values from all scenarios
        all_values = []
        for scenario_name in self.scenario_names:
            if scenario_name in self.data[chain_id]:
                all_values.extend(self.data[chain_id][scenario_name])

        if not all_values:
            return 0, 100, tick_spacing

        # Calculate global min/max
        global_min = np.min(all_values)
        global_max = np.max(all_values)

        # Start y_min from tick boundary BELOW global_min
        y_min = np.floor(global_min / tick_spacing) * tick_spacing

        # Ensure y_min is at least 1 tick BELOW the minimum data value
        if global_min - y_min < tick_spacing * 0.1:  # Almost on boundary
            y_min -= tick_spacing

        # Calculate y_max based on FIXED tick count
        # num_ticks includes both endpoints, so (num_ticks - 1) intervals
        y_max = y_min + (num_ticks - 1) * tick_spacing

        return y_min, y_max, tick_spacing

    def export_statistics_table(self):
        """
        Export statistics to CSV and human-readable text table
        """
        print("\n💾 Exporting statistics table...")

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
                    'mean_ms': round(stats['mean'], 2),
                    'std_ms': round(stats['std'], 2),
                    'max_ms': round(stats['max'], 2)
                }
                rows.append(row)

        if rows:
            df = pd.DataFrame(rows)

            # Export CSV
            csv_path = os.path.join(self.output_dir, "statistics_table.csv")
            df.to_csv(csv_path, index=False)
            print(f"✅ CSV saved: {csv_path}")

            # Export human-readable text table
            txt_path = os.path.join(self.output_dir, "statistics_table.txt")
            with open(txt_path, 'w') as f:
                f.write("=" * 100 + "\n")
                f.write("Five Scenario Comparison - Statistics Table\n")
                f.write("=" * 100 + "\n\n")
                f.write(df.to_string(index=False))
                f.write("\n\n")
                f.write("=" * 100 + "\n")
            print(f"✅ Text table saved: {txt_path}")

            # Console output
            print("\n📋 Statistics Table:")
            print(df.to_string(index=False))
        else:
            print("⚠️  No statistics to export")

    def run_analysis(self):
        """
        Run complete analysis workflow
        """
        print("=" * 80)
        print("🚀 Five Scenario Comparison Analysis (Box Plot)")
        print("=" * 80)

        # 1. Load data
        for exp_dir, scenario_name in zip(self.exp_dirs, self.scenario_names):
            chain_max_values = self.load_max_values(exp_dir, scenario_name)

            # Store data
            for chain_id, max_values in chain_max_values.items():
                self.data[chain_id][scenario_name] = max_values

        # 2. Calculate statistics
        self.calculate_statistics()

        # 3. Generate plots
        print("\n" + "=" * 80)
        print("📊 Generating box plot comparisons...")
        print("=" * 80)

        for chain_id in sorted(self.data.keys()):
            self.plot_boxplot_comparison(chain_id)

        # 4. Export statistics table
        print("\n" + "=" * 80)
        self.export_statistics_table()

        # 5. Complete
        print("\n" + "=" * 80)
        print(f"✅ Analysis complete!")
        print(f"📁 Results saved to: {self.output_dir}/")
        print("=" * 80)


def main():
    """Main function"""

    if len(sys.argv) != 6:
        print("Usage: python five_scenario_comparison.py <vanilla_dir> <phase0_start_dir> <phase0_proposed_dir> <opt_start_dir> <opt_proposed_dir>")
        print()
        print("Arguments:")
        print("  vanilla_dir: Vanilla-K3s experiment folder")
        print("  phase0_start_dir: Phase 0 with StartContainer Hook experiment folder")
        print("  phase0_proposed_dir: Phase 0 with Proposed experiment folder")
        print("  opt_start_dir: Optimized Phase with StartContainer Hook experiment folder")
        print("  opt_proposed_dir: Optimized Phase with Proposed experiment folder")
        print()
        print("Example:")
        print("  python five_scenario_comparison.py \\")
        print("      experiments/vanilla \\")
        print("      experiments/phase0_start \\")
        print("      experiments/phase0_proposed \\")
        print("      experiments/opt_start \\")
        print("      experiments/opt_proposed")
        sys.exit(1)

    # Parse arguments
    exp_dirs = [os.path.abspath(arg) for arg in sys.argv[1:6]]
    output_dir = 'data/five_scenario_comparison'

    # Check directory existence
    scenario_labels = ['Vanilla-K3s', 'Phase 0 + StartContainer', 'Phase 0 + Proposed',
                      'Optimized + StartContainer', 'Optimized + Proposed']

    for exp_dir, label in zip(exp_dirs, scenario_labels):
        if not os.path.exists(exp_dir):
            print(f"❌ Error: Directory not found: {exp_dir}")
            print(f"   (Scenario: {label})")
            sys.exit(1)

    # Run analysis
    analyzer = FiveScenarioAnalyzer(exp_dirs, output_dir)
    analyzer.run_analysis()


if __name__ == "__main__":
    main()
