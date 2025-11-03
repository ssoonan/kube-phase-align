#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
컨테이너화된 시스템 성능 데이터 분석 스크립트

사용법:
    python run_analysis.py [logs_dir]

    logs_dir: 분석할 로그 디렉토리 (기본값: logs)

예시:
    python run_analysis.py                              # logs 디렉토리 분석
    python run_analysis.py ../../evaluation/results/logs_10ms_50pct  # 특정 실험 분석
"""

from plot_analysis import ContainerDataAnalyzer
import os
import sys
import glob
import pandas as pd
from pathlib import Path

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


def main():
    """모든 환경의 로그 데이터를 분석합니다."""
    # 커맨드 라인 인자 파싱
    if len(sys.argv) > 1:
        # 단일 디렉토리 분석 모드
        logs_dir = sys.argv[1]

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
        # 다중 환경 분석 모드 (기본)
        print("🚀 다중 환경 시스템 성능 분석 시작...")
        print("💡 특정 디렉토리만 분석하려면: python run_analysis.py <logs_dir>")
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
