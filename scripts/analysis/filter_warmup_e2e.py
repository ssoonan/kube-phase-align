#!/usr/bin/env python3
"""
Filter E2E Chain CSV Files - Remove Warmup Period Data

This script processes experiment results to remove warmup period data from E2E chain CSVs.
For each chain, it finds the maximum arrival_time_us among all tasks where task_id=1,
then filters E2E data to only include entries after this threshold.

Usage:
    python filter_warmup_e2e.py <experiment_folder>

Example:
    python filter_warmup_e2e.py experiments/experiment_20260114_151907_agx-orin_in-phase
"""

import argparse
import sys
from pathlib import Path
import pandas as pd
import shutil
from typing import Dict, List, Optional

# Chain task mappings
CHAIN_TASKS = {
    1: ['lidar-grabber', 'localization', 'ekf', 'planner', 'dasm'],
    2: ['canbus-polling', 'localization', 'ekf', 'planner', 'dasm'],
    3: ['sfm', 'planner', 'dasm'],
    4: ['lane', 'planner', 'dasm'],
    5: ['detection', 'planner', 'dasm']
}


def find_warmup_threshold(run_dir: Path, chain_id: int) -> Optional[float]:
    """
    Find the warmup threshold for a given chain.

    Returns the maximum arrival_time_us among all tasks in the chain where task_id == 1.

    Args:
        run_dir: Path to the run directory
        chain_id: Chain ID (1-5)

    Returns:
        Maximum arrival_time_us value, or None if no data found
    """
    tasks = CHAIN_TASKS.get(chain_id, [])
    max_arrival_time = None

    for task_name in tasks:
        csv_path = run_dir / f"individual_task_{task_name}.csv"

        if not csv_path.exists():
            print(f"  Warning: Missing {csv_path.name}")
            continue

        try:
            df = pd.read_csv(csv_path)

            # Validate required columns
            if 'task_id' not in df.columns or 'arrival_time_us' not in df.columns:
                print(f"  Warning: Missing required columns in {csv_path.name}")
                continue

            # Filter for task_id == 1
            task_id_1 = df[df['task_id'] == 1]

            if task_id_1.empty:
                print(f"  Warning: No task_id=1 entries in {csv_path.name}")
                continue

            # Get max arrival_time_us for this task
            task_max = task_id_1['arrival_time_us'].max()

            if max_arrival_time is None or task_max > max_arrival_time:
                max_arrival_time = task_max

        except Exception as e:
            print(f"  Error reading {csv_path.name}: {e}")
            continue

    return max_arrival_time


def filter_e2e_csv(input_path: Path, output_path: Path, threshold: float) -> int:
    """
    Filter E2E CSV to remove warmup period data.

    Args:
        input_path: Input CSV file path
        output_path: Output CSV file path
        threshold: Warmup threshold (minimum arrival_time_us to keep)

    Returns:
        Number of rows retained after filtering
    """
    try:
        df = pd.read_csv(input_path)

        # Validate required column
        if 'arrival_time_us' not in df.columns:
            print(f"  Error: Missing 'arrival_time_us' column in {input_path.name}")
            return 0

        # Filter data
        original_count = len(df)
        filtered_df = df[df['arrival_time_us'] >= threshold]
        filtered_count = len(filtered_df)

        # Save filtered data
        output_path.parent.mkdir(parents=True, exist_ok=True)
        filtered_df.to_csv(output_path, index=False)

        removed_count = original_count - filtered_count
        print(f"    Filtered: {original_count} -> {filtered_count} rows (removed {removed_count})")

        return filtered_count

    except Exception as e:
        print(f"  Error processing {input_path.name}: {e}")
        return 0


def copy_csv_files(src_dir: Path, dst_dir: Path, pattern: str):
    """
    Copy CSV files matching pattern from source to destination.

    Args:
        src_dir: Source directory
        dst_dir: Destination directory
        pattern: Glob pattern for files to copy
    """
    dst_dir.mkdir(parents=True, exist_ok=True)

    for csv_file in src_dir.glob(pattern):
        dst_file = dst_dir / csv_file.name
        shutil.copy2(csv_file, dst_file)


def process_run(run_dir: Path, output_run_dir: Path) -> Dict[int, int]:
    """
    Process a single run directory.

    Args:
        run_dir: Input run directory
        output_run_dir: Output run directory

    Returns:
        Dictionary mapping chain_id to number of filtered rows
    """
    print(f"\nProcessing: {run_dir.name}")
    results = {}

    # Process each chain
    for chain_id in range(1, 6):
        print(f"  Chain {chain_id}:")

        # Find warmup threshold
        threshold = find_warmup_threshold(run_dir, chain_id)

        if threshold is None:
            print(f"    Warning: Could not determine warmup threshold")
            continue

        print(f"    Warmup threshold: {threshold:.2f} us")

        # Filter E2E CSV
        input_e2e = run_dir / f"e2e_chain_{chain_id}.csv"
        output_e2e = output_run_dir / f"e2e_chain_{chain_id}.csv"

        if not input_e2e.exists():
            print(f"    Warning: Missing {input_e2e.name}")
            continue

        filtered_count = filter_e2e_csv(input_e2e, output_e2e, threshold)
        results[chain_id] = filtered_count

    # Copy individual and middle task CSVs
    print("  Copying individual_task_*.csv files...")
    copy_csv_files(run_dir, output_run_dir, "individual_task_*.csv")

    print("  Copying middle_task_*.csv files...")
    copy_csv_files(run_dir, output_run_dir, "middle_task_*.csv")

    return results


def main():
    parser = argparse.ArgumentParser(
        description='Filter E2E chain CSVs to remove warmup period data',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__
    )
    parser.add_argument(
        'experiment_folder',
        type=str,
        help='Path to experiment folder (e.g., experiments/experiment_20260114_151907_agx-orin_in-phase)'
    )

    args = parser.parse_args()

    # Validate input folder
    input_folder = Path(args.experiment_folder)
    if not input_folder.exists():
        print(f"Error: Folder does not exist: {input_folder}")
        sys.exit(1)

    if not input_folder.is_dir():
        print(f"Error: Not a directory: {input_folder}")
        sys.exit(1)

    # Create output folder with _warmup suffix
    output_folder = input_folder.parent / f"{input_folder.name}_warmup"
    print(f"Input folder:  {input_folder}")
    print(f"Output folder: {output_folder}")

    # Find all run directories
    run_dirs = sorted(input_folder.glob("scenario1_run_*"))

    if not run_dirs:
        print(f"Error: No scenario1_run_* directories found in {input_folder}")
        sys.exit(1)

    print(f"\nFound {len(run_dirs)} run directories")

    # Process each run
    total_stats = {chain_id: [] for chain_id in range(1, 6)}

    for run_dir in run_dirs:
        output_run_dir = output_folder / run_dir.name
        results = process_run(run_dir, output_run_dir)

        for chain_id, count in results.items():
            total_stats[chain_id].append(count)

    # Print summary
    print("\n" + "="*60)
    print("SUMMARY")
    print("="*60)

    for chain_id in range(1, 6):
        counts = total_stats[chain_id]
        if counts:
            avg_count = sum(counts) / len(counts)
            print(f"Chain {chain_id}: Average {avg_count:.1f} rows retained per run")
        else:
            print(f"Chain {chain_id}: No data processed")

    print(f"\nOutput saved to: {output_folder}")
    print("Done!")


if __name__ == '__main__':
    main()
