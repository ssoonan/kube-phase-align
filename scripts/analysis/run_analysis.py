#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
컨테이너화된 시스템 성능 데이터 분석 스크립트

사용법:
    python run_analysis.py [options] [logs_dir1] [logs_dir2] ...

    옵션:
        --multi: 상위 폴더의 모든 하위 디렉토리를 자동으로 분석
        --help: 도움말 표시

    logs_dir: 분석할 로그 디렉토리 (기본값: 다중 환경 모드)

예시:
    python run_analysis.py                              # 다중 환경 분석 (logs, logs/docker, logs/k8s)
    python run_analysis.py experiments/exp1             # 단일 디렉토리 분석
    python run_analysis.py --multi experiments          # experiments 폴더의 모든 하위 디렉토리 분석
    python run_analysis.py --multi experiments1 experiments2  # 여러 상위 폴더의 모든 하위 디렉토리 분석
"""

from plot_analysis import ContainerDataAnalyzer
import os
import sys
import glob
import pandas as pd
from pathlib import Path
import argparse

def analyze_environment(env_name, logs_path, output_path):
    """특정 환경의 로그 데이터를 분석합니다."""
    print(f"🚀 {env_name} 환경 성능 분석 시작...")

    # 환경별 분석기 생성
    analyzer = ContainerDataAnalyzer(data_dir=logs_path, output_dir=output_path)

    # 환경별 로그 파일 검색 (CSV 형식으로 변경)
    e2e_files = glob.glob(f"{logs_path}/e2e_chain_*.csv")
    individual_files = glob.glob(f"{logs_path}/individual_task_*.csv")

    if not e2e_files and not individual_files:
        print(f"⚠️  {env_name} 환경에 로그 파일이 없습니다. 건너뜁니다.")
        return False

    print(f"📁 발견된 E2E 파일: {len(e2e_files)}개")
    for file in e2e_files:
        print(f"   - {os.path.basename(file)}")

    print(f"📁 발견된 Individual Task 파일: {len(individual_files)}개")
    for file in individual_files:
        print(f"   - {os.path.basename(file)}")
    
    print("\n" + "="*60)
    
    # E2E 데이터 분석
    if e2e_files:
        print("📊 E2E Response Time 분석 중...")
        for file in e2e_files:
            # 파일명에서 체인 ID 추출 (e2e_chain_1.csv -> Chain 1)
            import re
            match = re.search(r'chain_(\d+)', file)
            if match:
                chain_id = match.group(1)
                chain_name = f"{env_name} Chain {chain_id}"
            else:
                chain_name = f"{env_name} " + os.path.basename(file).replace('.csv', '').replace('_', ' ').title()
            print(f"\n🔍 분석 중: {chain_name}")

            # 데이터 로드
            df = analyzer.load_e2e_response_data(os.path.basename(file))
            if df is not None:
                # 히스토그램 생성
                analyzer.plot_e2e_response_time_histogram(df, chain_name, save_plot=True)
                # 시계열 플롯 생성
                analyzer.plot_e2e_time_series(df, chain_name, save_plot=True)
    
    # Individual 태스크 데이터 분석
    if individual_files:
        print("\n📊 Individual Task Response Time 분석 중...")
        all_individual_stats = []  # 모든 개별 태스크 통계를 저장할 리스트

        for file in individual_files:
            # 파일명에서 태스크 이름 추출 (individual_task_detection.csv -> detection)
            import re
            filename = os.path.basename(file)
            match = re.search(r'individual_task_(.+?)\.csv', filename)
            if match:
                task_name = match.group(1)
                chain_name = f"{env_name} {task_name.title()}"
            else:
                chain_name = f"{env_name} " + filename.replace('.csv', '').replace('_', ' ').title()
            print(f"\n🔍 분석 중: {chain_name}")

            # 데이터 로드
            df = analyzer.load_individual_response_data(filename)
            if df is not None:
                # 개별 태스크 PDF/CDF 플롯 생성
                analyzer.plot_individual_task_response_pdf_cdf(df, chain_name, save_plot=True)

                # 개별 태스크 통계 계산
                stats_df = analyzer.calculate_individual_task_statistics(df, chain_name)
                if stats_df is not None:
                    all_individual_stats.append(stats_df)

        # 모든 개별 태스크 통계를 하나의 CSV로 저장
        if all_individual_stats:
            combined_stats = pd.concat(all_individual_stats, ignore_index=True)
            csv_filename = f"individual_task_statistics_{env_name.lower().replace(' ', '_')}.csv"
            analyzer.export_individual_task_statistics_to_csv(combined_stats, csv_filename)
    
    print(f"\n✅ {env_name} 환경 분석 완료!")
    return True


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


def print_help():
    """도움말을 출력합니다."""
    print("""
컨테이너화된 시스템 성능 데이터 분석 스크립트

사용법:
    python run_analysis.py [options] [logs_dir1] [logs_dir2] ...

옵션:
    --multi         상위 폴더의 모든 하위 디렉토리를 자동으로 분석
    --help, -h      이 도움말 표시

인자:
    logs_dir        분석할 로그 디렉토리 경로 (여러 개 가능)

예시:
    # 기본 다중 환경 분석 (logs, logs/docker, logs/k8s)
    python run_analysis.py

    # 단일 디렉토리 분석
    python run_analysis.py experiments/exp1

    # experiments 폴더의 모든 하위 디렉토리 자동 분석
    python run_analysis.py --multi experiments

    # 여러 상위 폴더의 모든 하위 디렉토리 자동 분석
    python run_analysis.py --multi experiments1 experiments2
    """)


def main():
    """모든 환경의 로그 데이터를 분석합니다."""
    # 커맨드 라인 인자 파싱
    parser = argparse.ArgumentParser(
        description='컨테이너화된 시스템 성능 데이터 분석',
        add_help=False  # 커스텀 도움말 사용
    )
    parser.add_argument('--multi', action='store_true',
                        help='여러 디렉토리를 한 번에 분석')
    parser.add_argument('--help', '-h', action='store_true',
                        help='도움말 표시')
    parser.add_argument('directories', nargs='*',
                        help='분석할 로그 디렉토리 (여러 개 가능)')

    args = parser.parse_args()

    # 도움말 표시
    if args.help:
        print_help()
        sys.exit(0)

    if args.directories:
        # 디렉토리가 주어진 경우
        if args.multi:
            # 다중 디렉토리 분석 모드: 상위 폴더의 하위 디렉토리 자동 탐색
            print("🚀 다중 디렉토리 분석 모드 (자동 탐색)")
            print(f"📁 상위 폴더 수: {len(args.directories)}개")
            print("="*60)

            # 모든 상위 폴더에서 하위 디렉토리 찾기
            all_log_dirs = []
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

            if not all_log_dirs:
                print("\n❌ 분석할 로그 디렉토리를 찾을 수 없습니다.")
                sys.exit(1)

            print(f"\n📊 총 {len(all_log_dirs)}개 디렉토리를 분석합니다.")
            print("="*60)

            analyzed_count = 0

            for logs_dir in all_log_dirs:
                # 로그 디렉토리 존재 확인
                if not os.path.exists(logs_dir):
                    print(f"⚠️  디렉토리를 찾을 수 없습니다. 건너뜁니다: {logs_dir}")
                    print("="*60)
                    continue

                # 디렉토리 이름에서 환경 이름 추출
                dir_name = os.path.basename(os.path.normpath(logs_dir))
                env_name = dir_name.replace('logs_', '').replace('_', ' ').title()

                # 출력 디렉토리 설정
                output_dir = f"data/{dir_name}"
                Path(output_dir).mkdir(parents=True, exist_ok=True)

                print(f"\n📁 로그 디렉토리: {logs_dir}")
                print(f"📊 출력 디렉토리: {output_dir}")
                print("-"*60)

                # 분석 수행
                if analyze_environment(env_name, logs_dir, output_dir):
                    analyzed_count += 1

                print("="*60)

            if analyzed_count > 0:
                print(f"\n✅ 총 {analyzed_count}개 디렉토리의 분석이 완료되었습니다!")
                print("📁 data/ 폴더의 각 하위 폴더에서 생성된 그래프를 확인하세요.")

                # 모든 분석 결과 요약 출력
                print(f"\n📋 분석 완료된 디렉토리 목록:")
                for d in all_log_dirs[:analyzed_count]:
                    dir_name = os.path.basename(os.path.normpath(d))
                    print(f"   ✓ {d} → data/{dir_name}/")
            else:
                print("\n⚠️  분석할 로그 파일이 없습니다.")

        else:
            # 단일 디렉토리 분석 모드
            logs_dir = args.directories[0]

            # 로그 디렉토리 존재 확인
            if not os.path.exists(logs_dir):
                print(f"❌ 오류: 로그 디렉토리를 찾을 수 없습니다: {logs_dir}")
                sys.exit(1)

            # 디렉토리 이름에서 환경 이름 추출
            dir_name = os.path.basename(os.path.normpath(logs_dir))
            env_name = dir_name.replace('logs_', '').replace('_', ' ').title()

            # 출력 디렉토리 설정
            output_dir = f"data/{dir_name}"
            Path(output_dir).mkdir(parents=True, exist_ok=True)

            print("🚀 단일 디렉토리 분석 모드")
            print(f"📁 로그 디렉토리: {logs_dir}")
            print(f"📊 출력 디렉토리: {output_dir}")
            print("="*60)

            # 분석 수행
            if analyze_environment(env_name, logs_dir, output_dir):
                print(f"\n✅ 분석이 완료되었습니다!")
                print(f"📁 {output_dir}/ 폴더에서 생성된 그래프를 확인하세요.")
            else:
                print("\n⚠️  분석할 로그 파일이 없습니다.")

    else:
        # 디렉토리가 주어지지 않은 경우: 기본 다중 환경 분석 모드
        print("🚀 다중 환경 시스템 성능 분석 시작...")
        print("💡 특정 디렉토리만 분석하려면: python run_analysis.py <logs_dir>")
        print("💡 여러 디렉토리를 분석하려면: python run_analysis.py <dir1> <dir2> ...")
        print("="*60)

        # 환경별 로그 경로와 출력 경로 정의
        environments = [
            ("Bare Metal", "logs", "data/baremetal"),
            ("Docker", "logs/docker", "data/docker"),
            ("Kubernetes", "logs/k8s", "data/k8s")
        ]

        analyzed_count = 0

        for env_name, logs_path, output_path in environments:
            # 출력 디렉토리 생성
            Path(output_path).mkdir(parents=True, exist_ok=True)

            # 환경별 분석 수행
            if analyze_environment(env_name, logs_path, output_path):
                analyzed_count += 1

            print("\n" + "="*60)

        if analyzed_count > 0:
            print(f"\n✅ 총 {analyzed_count}개 환경의 분석이 완료되었습니다!")
            print("📁 data/ 폴더의 환경별 하위 폴더에서 생성된 그래프를 확인하세요.")

            # 환경별 비교 플롯 생성
            print("\n🚀 환경별 비교 분석 시작...")
            comparison_analyzer = ContainerDataAnalyzer(data_dir=".", output_dir="data/comparisons")
            comparison_analyzer.create_all_environment_comparisons(save_plot=True)
        else:
            print("\n⚠️  분석할 로그 파일이 없습니다.")


if __name__ == "__main__":
    main()
