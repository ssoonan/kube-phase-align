import pandas as pd
import matplotlib.pyplot as plt
plt.interactive(False)
import numpy as np
import os
from pathlib import Path
import seaborn as sns

class ContainerDataAnalyzer:
    """컨테이너화된 시스템의 성능 데이터를 분석하고 시각화하는 클래스"""
    
    def __init__(self, data_dir=".", output_dir="data"):
        """
        Args:
            data_dir (str): 데이터 파일들이 있는 디렉토리 경로
            output_dir (str): 그래프를 저장할 디렉토리 경로
        """
        self.data_dir = Path(data_dir)
        self.output_dir = Path(output_dir)
        
        # 출력 디렉토리가 없으면 생성
        self.output_dir.mkdir(exist_ok=True)
        
        plt.style.use('default')
        sns.set_palette("husl")
    
    def load_e2e_response_data(self, filename):
        """
        E2E response time 데이터를 로드합니다.

        Args:
            filename (str): E2E response time 파일명 (예: 'e2e_response_time_chain_5.txt')

        Returns:
            pd.DataFrame: 로드된 데이터프레임
        """
        file_path = self.data_dir / filename

        try:
            # 파일을 읽어서 파싱
            data = []
            with open(file_path, 'r') as f:
                for line in f:
                    line = line.strip()
                    if not line:
                        continue

                    # 각 라인을 파싱
                    parts = line.split(',')
                    if len(parts) >= 4:
                        task_type = parts[0]

                        # key=value 형식의 데이터 추출
                        row_data = {'task_type': task_type}
                        for part in parts[1:]:
                            if '=' in part:
                                key, value = part.split('=', 1)
                                try:
                                    row_data[key] = float(value)
                                except ValueError:
                                    row_data[key] = value

                        data.append(row_data)

            df = pd.DataFrame(data)

            # 컬럼명 정리
            if 'e2e_response_time_us' in df.columns:
                df['e2e_response_time_ms'] = df['e2e_response_time_us'] / 1000

            # Filter out outliers > 1000ms (1,000,000 μs)
            original_count = len(df)
            filtered_count = 0
            if 'e2e_response_time_us' in df.columns:
                outliers = df['e2e_response_time_us'] > 1000000
                filtered_count = outliers.sum()
                df = df[~outliers].reset_index(drop=True)

            print(f"✅ E2E 데이터 로드 완료: {len(df)}개 샘플 (원본: {original_count}개)")
            if filtered_count > 0:
                print(f"⚠️  필터링된 이상치 (>1000ms): {filtered_count}개")
            print(f"📋 컬럼: {list(df.columns)}")
            return df

        except Exception as e:
            print(f"❌ 파일 로드 실패 ({filename}): {e}")
            return None
    
    def load_individual_response_data(self, filename):
        """
        개별 태스크 response time 데이터를 로드합니다.
        
        Args:
            filename (str): 개별 response time 파일명 (예: 'response_time_chain_1.txt')
            
        Returns:
            pd.DataFrame: 로드된 데이터프레임
        """
        file_path = self.data_dir / filename
        
        try:
            # 파일을 읽어서 파싱
            data = []
            with open(file_path, 'r') as f:
                for line in f:
                    line = line.strip()
                    if not line:
                        continue
                    
                    # 각 라인을 파싱
                    parts = line.split(',')
                    if len(parts) >= 2:
                        task_type = parts[0]
                        
                        # key=value 형식의 데이터 추출
                        row_data = {'task_type': task_type}
                        for part in parts[1:]:
                            if '=' in part:
                                key, value = part.split('=', 1)
                                try:
                                    row_data[key] = float(value)
                                except ValueError:
                                    row_data[key] = value
                        
                        data.append(row_data)
            
            df = pd.DataFrame(data)
            
            # 마이크로초를 밀리초로 변환
            if 'response_time_us' in df.columns:
                df['response_time_ms'] = df['response_time_us'] / 1000
            if 'arrival_time_us' in df.columns:
                df['arrival_time_ms'] = df['arrival_time_us'] / 1000
            if 'end_time_us' in df.columns:
                df['end_time_ms'] = df['end_time_us'] / 1000
            
            print(f"✅ 개별 태스크 데이터 로드 완료: {len(df)}개 샘플")
            print(f"📋 컬럼: {list(df.columns)}")
            return df
            
        except Exception as e:
            print(f"❌ 파일 로드 실패 ({filename}): {e}")
            return None
    
    def calculate_individual_task_statistics(self, df, chain_name="Unknown"):
        """
        개별 태스크들의 response time 통계를 계산합니다.
        
        Args:
            df (pd.DataFrame): 개별 태스크 response time 데이터
            chain_name (str): 체인 이름
            
        Returns:
            pd.DataFrame: 태스크별 통계 데이터
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return None
        
        # response time 컬럼 확인
        response_time_col = None
        if 'response_time_us' in df.columns:
            response_time_col = 'response_time_us'
        elif 'response_time_ms' in df.columns:
            response_time_col = 'response_time_ms'
        else:
            print("❌ response time 컬럼을 찾을 수 없습니다.")
            return None
        
        # 태스크별 통계 계산
        stats_data = []
        
        for task_type in df['task_type'].unique():
            task_data = df[df['task_type'] == task_type][response_time_col]
            
            if len(task_data) > 0:
                stats = {
                    'chain': chain_name,
                    'task_name': task_type,
                    'count': len(task_data),
                    'mean_ms': task_data.mean() / 1000 if 'us' in response_time_col else task_data.mean(),
                    'std_ms': task_data.std() / 1000 if 'us' in response_time_col else task_data.std(),
                    'min_ms': task_data.min() / 1000 if 'us' in response_time_col else task_data.min(),
                    'percentile_99_ms': np.percentile(task_data, 99) / 1000 if 'us' in response_time_col else np.percentile(task_data, 99),
                    'percentile_99_9_ms': np.percentile(task_data, 99.9) / 1000 if 'us' in response_time_col else np.percentile(task_data, 99.9),
                    'max_ms': task_data.max() / 1000 if 'us' in response_time_col else task_data.max(),
                    'unit': 'milliseconds'
                }
                stats_data.append(stats)
                
                # 개별 통계 출력
                print(f"\n📊 {task_type} Response Time 통계 ({chain_name})")
                print(f"  - 샘플 수: {stats['count']}")
                print(f"  - 평균: {stats['mean_ms']:.1f} ms")
                print(f"  - 표준편차: {stats['std_ms']:.1f} ms")
                print(f"  - 최소값: {stats['min_ms']:.1f} ms")
                print(f"  - 99% percentile: {stats['percentile_99_ms']:.1f} ms")
                print(f"  - 99.9% percentile: {stats['percentile_99_9_ms']:.1f} ms")
                print(f"  - 최대값: {stats['max_ms']:.1f} ms")
        
        return pd.DataFrame(stats_data)
    
    def export_individual_task_statistics_to_csv(self, stats_df, output_filename):
        """
        개별 태스크 통계를 CSV 파일로 저장합니다.
        
        Args:
            stats_df (pd.DataFrame): 통계 데이터프레임
            output_filename (str): 출력 파일명
        """
        if stats_df is None or stats_df.empty:
            print("❌ 저장할 통계 데이터가 없습니다.")
            return
        
        try:
            csv_path = self.output_dir / output_filename
            stats_df.to_csv(csv_path, index=False, float_format='%.2f')
            print(f"✅ 개별 태스크 통계 CSV 저장됨: {csv_path}")
            
            # CSV 내용 미리보기
            print(f"\n📋 저장된 통계 데이터 미리보기:")
            print(stats_df.to_string(index=False))
            
        except Exception as e:
            print(f"❌ CSV 저장 실패: {e}")
    
    def get_chain_info(self, chain_name):
        """
        체인 정보를 반환합니다.
        
        Args:
            chain_name (str): 체인 이름
            
        Returns:
            str: 체인 구성 정보
        """
        chain_info = {
            "chain 1": "LiDAR → Localization → EKF → Planner",
            "chain 2": "SFM → Planner", 
            "chain 3": "Lane → Planner",
            "chain 4": "Detection → Planner"
        }
        # Chain ID 추출 시도
        import re
        match = re.search(r'chain[_\s]*(\d+)', chain_name.lower())
        if match:
            chain_id = match.group(1)
            key = f"chain {chain_id}"
            return chain_info.get(key, f"Chain {chain_id}")
        return chain_info.get(chain_name.lower(), f"Chain {chain_name}")
    
    def plot_e2e_response_time_histogram(self, df, chain_name="Unknown", save_plot=True):
        """
        E2E response time의 PDF/CDF 히스토그램을 그립니다.
        
        Args:
            df (pd.DataFrame): E2E response time 데이터
            chain_name (str): 체인 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        # 통계 계산
        response_times = df['e2e_response_time_us']
        mean_val = response_times.mean()
        std_val = response_times.std()
        min_val = response_times.min()
        max_val = response_times.max()
        percentile_99 = np.percentile(response_times, 99)
        percentile_99_9 = np.percentile(response_times, 99.9)
        
        # 체인 구성 정보 가져오기
        chain_info = self.get_chain_info(chain_name)
        
        # 서브플롯 생성 (PDF와 CDF) - 더 조밀한 간격
        fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(14, 8))
        plt.subplots_adjust(hspace=0.3)
        
        # PDF (확률밀도함수) 플롯
        response_times_ms = response_times / 1000  # Convert to milliseconds
        bin_width = 0.5  # millisecond 단위 폭
        bins = np.arange(response_times_ms.min(), response_times_ms.max() + bin_width, bin_width)
        n, bins_edges, patches = ax1.hist(response_times_ms, bins=bins, alpha=0.7, 
                                         color='skyblue', edgecolor='black', 
                                         density=True, label='PDF')
        
        # 통계선 추가 (PDF)
        ax1.axvline(min_val/1000, color='green', linestyle='--', linewidth=2, label=f'Min: {min_val/1000:.1f} ms')
        ax1.axvline(mean_val/1000, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val/1000:.1f} ms')
        ax1.axvline(percentile_99/1000, color='orange', linestyle='--', linewidth=2, label=f'99%: {percentile_99/1000:.1f} ms')
        ax1.axvline(percentile_99_9/1000, color='darkorange', linestyle='--', linewidth=2, label=f'99.9%: {percentile_99_9/1000:.1f} ms')
        ax1.axvline(max_val/1000, color='purple', linestyle='--', linewidth=2, label=f'Max: {max_val/1000:.1f} ms')
        
        ax1.set_title(f'E2E Response Time PDF - {chain_name}\n{chain_info}', fontsize=14, fontweight='bold')
        ax1.set_xlabel('Response Time (ms)', fontsize=12)
        ax1.set_ylabel('Probability Density', fontsize=12)
        ax1.legend(loc='upper right')
        ax1.grid(True, alpha=0.3)
        
        # CDF (누적분포함수) 플롯
        sorted_data_ms = np.sort(response_times_ms)
        y_cdf = np.arange(1, len(sorted_data_ms) + 1) / len(sorted_data_ms)
        ax2.plot(sorted_data_ms, y_cdf, linewidth=2, color='blue', label='CDF')
        
        # 통계선 추가 (CDF)
        ax2.axvline(min_val/1000, color='green', linestyle='--', linewidth=2, label=f'Min: {min_val/1000:.1f} ms')
        ax2.axvline(mean_val/1000, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val/1000:.1f} ms')
        ax2.axvline(percentile_99/1000, color='orange', linestyle='--', linewidth=2, label=f'99%: {percentile_99/1000:.1f} ms')
        ax2.axvline(percentile_99_9/1000, color='darkorange', linestyle='--', linewidth=2, label=f'99.9%: {percentile_99_9/1000:.1f} ms')
        ax2.axvline(max_val/1000, color='purple', linestyle='--', linewidth=2, label=f'Max: {max_val/1000:.1f} ms')

        # 99% 및 99.9% 수평선 추가
        ax2.axhline(0.99, color='orange', linestyle=':', alpha=0.7, label='99% line')
        ax2.axhline(0.999, color='darkorange', linestyle=':', alpha=0.7, label='99.9% line')
        
        ax2.set_title(f'E2E Response Time CDF - {chain_name}', fontsize=14, fontweight='bold')
        ax2.set_xlabel('Response Time (ms)', fontsize=12)
        ax2.set_ylabel('Cumulative Probability', fontsize=12)
        ax2.legend(loc='lower right')
        ax2.grid(True, alpha=0.3)
        ax2.set_ylim(0, 1)
        
        plt.tight_layout()
        
        # 통계 정보 출력
        print(f"\n📊 {chain_name} E2E Response Time 통계")
        print(f"  - 체인 구성: {chain_info}")
        print(f"  - 평균: {mean_val/1000:.1f} ms")
        print(f"  - 표준편차: {std_val/1000:.1f} ms")
        print(f"  - 최소값: {min_val/1000:.1f} ms")
        print(f"  - 99% percentile: {percentile_99/1000:.1f} ms")
        print(f"  - 99.9% percentile: {percentile_99_9/1000:.1f} ms")
        print(f"  - 최대값: {max_val/1000:.1f} ms")
        print(f"  - 샘플 수: {len(response_times)}")
        
        if save_plot:
            filename = self.output_dir / f"e2e_response_time_{chain_name.lower().replace(' ', '_')}.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
        #plt.show()
    
    def plot_individual_task_response_pdf_cdf(self, df, chain_name="Unknown", save_plot=True):
        """
        개별 태스크들의 response time PDF/CDF를 그립니다.
        
        Args:
            df (pd.DataFrame): 개별 태스크 데이터
            chain_name (str): 체인 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        # 태스크별로 데이터 분리
        tasks = df.groupby('task_type')
        task_names = list(tasks.groups.keys())
        
        # 각 태스크별로 개별 플롯 생성
        for task_name in task_names:
            task_data = tasks.get_group(task_name)
            response_times = task_data['response_time_us']
            
            if len(response_times) == 0:
                continue
                
            # 통계 계산
            mean_val = response_times.mean()
            std_val = response_times.std()
            min_val = response_times.min()
            max_val = response_times.max()
            percentile_99 = np.percentile(response_times, 99)
            percentile_99_9 = np.percentile(response_times, 99.9)
            
            # 서브플롯 생성 (PDF와 CDF) - 더 조밀한 간격
            fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(14, 8))
            plt.subplots_adjust(hspace=0.3)
            
            # PDF (확률밀도함수) 플롯
            response_times_ms = response_times / 1000  # Convert to milliseconds
            bin_width = 0.5  # millisecond 단위 폭
            bins = np.arange(response_times_ms.min(), response_times_ms.max() + bin_width, bin_width)
            n, bins_edges, patches = ax1.hist(response_times_ms, bins=bins, alpha=0.7, 
                                             color='lightcoral', edgecolor='black', 
                                             density=True, label='PDF')
            
            # 통계선 추가 (PDF)
            ax1.axvline(min_val/1000, color='green', linestyle='--', linewidth=2, label=f'Min: {min_val/1000:.1f} ms')
            ax1.axvline(mean_val/1000, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val/1000:.1f} ms')
            ax1.axvline(percentile_99/1000, color='orange', linestyle='--', linewidth=2, label=f'99%: {percentile_99/1000:.1f} ms')
            ax1.axvline(percentile_99_9/1000, color='darkorange', linestyle='--', linewidth=2, label=f'99.9%: {percentile_99_9/1000:.1f} ms')
            ax1.axvline(max_val/1000, color='purple', linestyle='--', linewidth=2, label=f'Max: {max_val/1000:.1f} ms')
            
            ax1.set_title(f'{task_name.upper()} Task Response Time PDF - {chain_name}', fontsize=14, fontweight='bold')
            ax1.set_xlabel('Response Time (ms)', fontsize=12)
            ax1.set_ylabel('Probability Density', fontsize=12)
            ax1.legend(loc='upper right')
            ax1.grid(True, alpha=0.3)
            
            # CDF (누적분포함수) 플롯
            sorted_data_ms = np.sort(response_times_ms)
            y_cdf = np.arange(1, len(sorted_data_ms) + 1) / len(sorted_data_ms)
            ax2.plot(sorted_data_ms, y_cdf, linewidth=2, color='darkblue', label='CDF')
            
            # 통계선 추가 (CDF)
            ax2.axvline(min_val/1000, color='green', linestyle='--', linewidth=2, label=f'Min: {min_val/1000:.1f} ms')
            ax2.axvline(mean_val/1000, color='red', linestyle='--', linewidth=2, label=f'Mean: {mean_val/1000:.1f} ms')
            ax2.axvline(percentile_99/1000, color='orange', linestyle='--', linewidth=2, label=f'99%: {percentile_99/1000:.1f} ms')
            ax2.axvline(percentile_99_9/1000, color='darkorange', linestyle='--', linewidth=2, label=f'99.9%: {percentile_99_9/1000:.1f} ms')
            ax2.axvline(max_val/1000, color='purple', linestyle='--', linewidth=2, label=f'Max: {max_val/1000:.1f} ms')

            # 99% 및 99.9% 수평선 추가
            ax2.axhline(0.99, color='orange', linestyle=':', alpha=0.7, label='99% line')
            ax2.axhline(0.999, color='darkorange', linestyle=':', alpha=0.7, label='99.9% line')
            
            ax2.set_title(f'{task_name.upper()} Task Response Time CDF - {chain_name}', fontsize=14, fontweight='bold')
            ax2.set_xlabel('Response Time (ms)', fontsize=12)
            ax2.set_ylabel('Cumulative Probability', fontsize=12)
            ax2.legend(loc='lower right')
            ax2.grid(True, alpha=0.3)
            ax2.set_ylim(0, 1)
            
            plt.tight_layout()
            
            # 통계 정보 출력
            print(f"\n📊 {task_name.upper()} Task Response Time 통계 - {chain_name}")
            print(f"  - 평균: {mean_val/1000:.1f} ms")
            print(f"  - 표준편차: {std_val/1000:.1f} ms")
            print(f"  - 최소값: {min_val/1000:.1f} ms")
            print(f"  - 99% percentile: {percentile_99/1000:.1f} ms")
            print(f"  - 99.9% percentile: {percentile_99_9/1000:.1f} ms")
            print(f"  - 최대값: {max_val/1000:.1f} ms")
            print(f"  - 샘플 수: {len(response_times)}")
            
            if save_plot:
                filename = self.output_dir / f"{task_name}_response_time_{chain_name.lower().replace(' ', '_')}.png"
                plt.savefig(filename, dpi=300, bbox_inches='tight')
                print(f"✅ 플롯 저장됨: {filename}")
            
            plt.show()

    def plot_individual_tasks_from_chain1(self, df, env_name, save_plot=True):
        """
        Chain 1의 개별 태스크들(LiDAR_GRABBER, Localization, EKF)을 분리하여 각각 비교 그래프를 생성합니다.
        
        Args:
            df (pd.DataFrame): Chain 1의 개별 태스크 데이터
            env_name (str): 환경 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        # Chain 1의 각 태스크 처리
        tasks = df['task_type'].unique()
        task_name_mapping = {
            'LIDAR_GRABBER': 'LiDAR Grabber',
            'LOCALIZATION': 'Localization', 
            'EKF': 'EKF'
        }
        
        for task in tasks:
            task_data = df[df['task_type'] == task]
            if len(task_data) == 0:
                continue
                
            display_name = task_name_mapping.get(task, task)
            self.plot_single_task_comparison(task_data, f"{env_name} {display_name}", save_plot=save_plot)
    
    def plot_single_task_comparison(self, df, task_title, save_plot=True):
        """
        단일 태스크의 response time 비교 박스플롯을 그립니다.
        
        Args:
            df (pd.DataFrame): 단일 태스크 데이터
            task_title (str): 태스크 제목
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        plt.figure(figsize=(10, 6))
        
        # Response time 데이터 추출
        response_times = df['response_time_ms'] if 'response_time_ms' in df.columns else df['response_time_us'] / 1000
        
        # 박스플롯 생성
        box_plot = plt.boxplot([response_times], labels=[f'{task_title}\n(n={len(df)})'], patch_artist=True)
        
        # 색상 설정
        box_plot['boxes'][0].set_facecolor('lightblue')
        box_plot['boxes'][0].set_alpha(0.7)
        
        # 통계 정보 표시
        mean_val = response_times.mean()
        median_val = response_times.median()
        std_val = response_times.std()
        percentile_99 = np.percentile(response_times, 99)
        
        plt.title(f'{task_title} Response Time Distribution', fontsize=16, fontweight='bold')
        plt.ylabel('Response Time (ms)', fontsize=12)
        plt.grid(True, alpha=0.3)
        
        # 통계 정보를 텍스트로 추가
        stats_text = f'Mean: {mean_val:.2f} ms\nMedian: {median_val:.2f} ms\nStd: {std_val:.2f} ms\n99th %ile: {percentile_99:.2f} ms'
        plt.text(0.02, 0.98, stats_text, transform=plt.gca().transAxes, 
                verticalalignment='top', bbox=dict(boxstyle='round', facecolor='white', alpha=0.8))
        
        if save_plot:
            # 파일명에서 특수문자 제거
            safe_filename = task_title.replace(' ', '_').replace('/', '_').lower()
            filename = self.output_dir / f"{safe_filename}_response_comparison.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
        plt.show()
            #plt.show()
    
    def plot_all_tasks_comparison_pdf_cdf(self, df, chain_name="Unknown", save_plot=True):
        """
        모든 태스크들의 response time을 한 플롯에서 비교합니다 (PDF/CDF).
        
        Args:
            df (pd.DataFrame): 개별 태스크 데이터
            chain_name (str): 체인 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        # 태스크별로 데이터 분리
        tasks = df.groupby('task_type')
        task_names = list(tasks.groups.keys())
        colors = plt.cm.Set1(np.linspace(0, 1, len(task_names)))
        
        # 서브플롯 생성 (PDF와 CDF 비교) - 더 조밀한 간격
        fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(14, 8))
        plt.subplots_adjust(hspace=0.3)
        
        for i, task_name in enumerate(task_names):
            task_data = tasks.get_group(task_name)
            response_times = task_data['response_time_us']
            
            if len(response_times) == 0:
                continue
            
            color = colors[i]
            
            # PDF 플롯
            response_times_ms = response_times / 1000  # Convert to milliseconds
            bins = np.linspace(response_times_ms.min(), response_times_ms.max(), 30)
            ax1.hist(response_times_ms, bins=bins, alpha=0.6, 
                    color=color, edgecolor='black', 
                    density=True, label=f'{task_name.upper()} (n={len(response_times)})')
            
            # CDF 플롯
            sorted_data_ms = np.sort(response_times_ms)
            y_cdf = np.arange(1, len(sorted_data_ms) + 1) / len(sorted_data_ms)
            ax2.plot(sorted_data_ms, y_cdf, linewidth=2, color=color, 
                    label=f'{task_name.upper()} (n={len(response_times)})')
        
        # PDF 설정
        ax1.set_title(f'All Tasks Response Time PDF Comparison - {chain_name}', fontsize=14, fontweight='bold')
        ax1.set_xlabel('Response Time (ms)', fontsize=12)
        ax1.set_ylabel('Probability Density', fontsize=12)
        ax1.legend()
        ax1.grid(True, alpha=0.3)
        
        # CDF 설정
        ax2.set_title(f'All Tasks Response Time CDF Comparison - {chain_name}', fontsize=14, fontweight='bold')
        ax2.set_xlabel('Response Time (ms)', fontsize=12)
        ax2.set_ylabel('Cumulative Probability', fontsize=12)
        ax2.legend()
        ax2.grid(True, alpha=0.3)
        ax2.set_ylim(0, 1)
        
        # 99% 수평선 추가
        ax2.axhline(0.99, color='gray', linestyle=':', alpha=0.7, label='99% line')
        
        plt.tight_layout()
        
        if save_plot:
            filename = self.output_dir / f"all_tasks_comparison_{chain_name.lower().replace(' ', '_')}.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
        #plt.show()
    
    def plot_individual_task_timeline(self, df, task_name="All Tasks", max_samples=100, save_plot=True):
        """
        개별 태스크들의 타임라인을 그립니다.
        
        Args:
            df (pd.DataFrame): 개별 태스크 데이터
            task_name (str): 태스크 이름
            max_samples (int): 표시할 최대 샘플 수
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        # 태스크별로 데이터 분리
        tasks = df.groupby('task_type')
        
        plt.figure(figsize=(16, 6))
        
        colors = plt.cm.Set3(np.linspace(0, 1, len(tasks)))
        
        for i, (task, task_data) in enumerate(tasks):
            # 샘플 수 제한
            if len(task_data) > max_samples:
                task_data = task_data.head(max_samples)
            
            response_times = task_data['response_time_ms'] if 'response_time_ms' in task_data.columns else task_data['response_time_us'] / 1000
            arrival_times = task_data['arrival_time_ms'] if 'arrival_time_ms' in task_data.columns else task_data['arrival_time_us'] / 1000
            
            plt.scatter(arrival_times, response_times, 
                       label=f'{task} (n={len(task_data)})', 
                       alpha=0.7, color=colors[i], s=30)
        
        plt.title(f'Task Response Times Over Time - {task_name}', fontsize=16, fontweight='bold')
        plt.xlabel('Arrival Time (ms)', fontsize=12)
        plt.ylabel('Response Time (ms)', fontsize=12)
        plt.legend(bbox_to_anchor=(1.05, 1), loc='upper left')
        plt.grid(True, alpha=0.3)
        
        if save_plot:
            filename = self.output_dir / f"task_timeline_{task_name.lower().replace(' ', '_')}.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
        #plt.show()
    
    def plot_task_response_comparison(self, df, save_plot=True):
        """
        태스크별 response time 비교 박스플롯을 그립니다.
        
        Args:
            df (pd.DataFrame): 개별 태스크 데이터
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        plt.figure(figsize=(14, 6))
        
        # 태스크별로 response time 분리
        task_names = df['task_type'].unique()
        response_data = []
        labels = []
        
        for task in task_names:
            task_data = df[df['task_type'] == task]
            response_times = task_data['response_time_ms'] if 'response_time_ms' in task_data.columns else task_data['response_time_us'] / 1000
            response_data.append(response_times)
            labels.append(f'{task}\n(n={len(task_data)})')
        
        # 박스플롯 생성
        box_plot = plt.boxplot(response_data, labels=labels, patch_artist=True)
        
        # 색상 설정
        colors = plt.cm.Set3(np.linspace(0, 1, len(response_data)))
        for patch, color in zip(box_plot['boxes'], colors):
            patch.set_facecolor(color)
            patch.set_alpha(0.7)
        
        plt.title('Response Time Comparison by Task', fontsize=16, fontweight='bold')
        plt.ylabel('Response Time (ms)', fontsize=12)
        plt.xlabel('Tasks', fontsize=12)
        plt.xticks(rotation=45, ha='right')
        plt.grid(True, alpha=0.3)
        
        if save_plot:
            filename = self.output_dir / "task_response_comparison.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
       #plt.show()
    
    def create_environment_comparison_plots(self, environments_data, chain_id, metric_type="e2e", save_plot=True):
        """
        baremetal과 k8s 환경을 오버레이하여 비교 플롯을 생성합니다.
        
        Args:
            environments_data (dict): 환경별 데이터 {'baremetal': df, 'k8s': df}
            chain_id (str): 체인 ID (1, 3, 4, 5)
            metric_type (str): 'e2e' 또는 'individual'
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if not environments_data:
            print("❌ 비교할 환경 데이터가 없습니다.")
            return
        
        fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(14, 8))
        plt.subplots_adjust(hspace=0.3)
        
        colors = {'baremetal': 'blue', 'k8s': 'red', 'docker': 'green'}
        alphas = {'baremetal': 0.7, 'k8s': 0.7, 'docker': 0.7}
        
        chain_info = self.get_chain_info(f"chain {chain_id}")
        
        # 통계 정보 수집
        stats_info = []
        
        for env_name, df in environments_data.items():
            if df is None or df.empty:
                continue
                
            color = colors.get(env_name, 'gray')
            alpha = alphas.get(env_name, 0.7)
            
            if metric_type == "e2e":
                response_times = df['e2e_response_time_us']
                label_suffix = "E2E Response Time"
                unit = "μs"
            else:
                response_times = df['response_time_us']
                label_suffix = "Response Time"
                unit = "μs"
            
            mean_val = response_times.mean()
            std_val = response_times.std()
            min_val = response_times.min()
            max_val = response_times.max()
            percentile_99 = np.percentile(response_times, 99)
            
            stats_info.append(f"{env_name.upper()}: μ={mean_val/1000:.1f}, σ={std_val/1000:.1f}, 99%={percentile_99/1000:.1f} ms")
            
            # PDF 플롯
            response_times_ms = response_times / 1000  # Convert to milliseconds
            bin_width = 0.5  # millisecond 단위 폭
            bins = np.arange(response_times_ms.min(), response_times_ms.max() + bin_width, bin_width)
            ax1.hist(response_times_ms, bins=bins, alpha=alpha, color=color, 
                    edgecolor='black', density=True, 
                    label=f'{env_name.upper()} (n={len(response_times)})')
            
            # CDF 플롯
            sorted_data_ms = np.sort(response_times_ms)
            y_cdf = np.arange(1, len(sorted_data_ms) + 1) / len(sorted_data_ms)
            ax2.plot(sorted_data_ms, y_cdf, linewidth=2, color=color, 
                    label=f'{env_name.upper()} (n={len(response_times)})')
        
        # PDF 설정
        ax1.set_title(f'Chain {chain_id} {label_suffix} PDF Comparison\n{chain_info}', 
                     fontsize=14, fontweight='bold')
        ax1.set_xlabel('Response Time (ms)', fontsize=12)
        ax1.set_ylabel('Probability Density', fontsize=12)
        ax1.legend(loc='upper right')
        ax1.grid(True, alpha=0.3)
        
        # CDF 설정
        ax2.set_title(f'Chain {chain_id} {label_suffix} CDF Comparison', 
                     fontsize=14, fontweight='bold')
        ax2.set_xlabel('Response Time (ms)', fontsize=12)
        ax2.set_ylabel('Cumulative Probability', fontsize=12)
        ax2.legend(loc='lower right')
        ax2.grid(True, alpha=0.3)
        ax2.set_ylim(0, 1)
        ax2.axhline(0.99, color='gray', linestyle=':', alpha=0.7, label='99% line')
        
        # 통계 정보를 텍스트로 추가
        stats_text = '\n'.join(stats_info)
        ax1.text(0.02, 0.98, stats_text, transform=ax1.transAxes, 
                verticalalignment='top', bbox=dict(boxstyle='round', facecolor='wheat', alpha=0.8),
                fontsize=10)
        
        plt.tight_layout()
        
        # 통계 정보 콘솔 출력
        print(f"\n📊 Chain {chain_id} {label_suffix} 환경 비교 통계")
        print(f"  - 체인 구성: {chain_info}")
        for stat in stats_info:
            print(f"  - {stat}")
        
        if save_plot:
            filename = self.output_dir / f"comparison_chain_{chain_id}_{metric_type}_{'-'.join(environments_data.keys())}.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 비교 플롯 저장됨: {filename}")
        
        # plt.show()
    
    def create_overlay_comparison_for_chain(self, chain_id, save_plot=True):
        """
        특정 체인에 대해 baremetal, docker, k8s 환경의 E2E 및 Individual Response Time을 비교합니다.
        
        Args:
            chain_id (str): 체인 ID (1, 3, 4, 5)
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        environments = {
            "baremetal": f"logs/e2e_response_chain_{chain_id}.txt",
            "docker": f"logs/docker/e2e_response_chain_{chain_id}.txt",
            "k8s": f"logs/k8s/e2e_response_chain_{chain_id}.txt"
        }
        
        # E2E 데이터 로드
        e2e_data = {}
        for env_name, file_path in environments.items():
            if os.path.exists(file_path):
                df = self.load_e2e_response_data(file_path)
                if df is not None and not df.empty:
                    e2e_data[env_name] = df
        
        if e2e_data:
            print(f"\n🔍 Chain {chain_id} E2E Response Time 환경 비교 중...")
            self.create_environment_comparison_plots(e2e_data, chain_id, "e2e", save_plot)
        else:
            print(f"❌ Chain {chain_id}에 대한 E2E 데이터를 찾을 수 없습니다.")
        
        # Individual 데이터 로드
        individual_environments = {
            "baremetal": f"logs/individual_response_chain_{chain_id}.txt",
            "docker": f"logs/docker/individual_response_chain_{chain_id}.txt",
            "k8s": f"logs/k8s/individual_response_chain_{chain_id}.txt"
        }
        
        individual_data = {}
        for env_name, file_path in individual_environments.items():
            if os.path.exists(file_path):
                df = self.load_individual_response_data(file_path)
                if df is not None and not df.empty:
                    individual_data[env_name] = df
        
        if individual_data:
            print(f"\n🔍 Chain {chain_id} Individual Response Time 환경 비교 중...")
            self.create_individual_task_comparisons(individual_data, chain_id, save_plot)
        else:
            print(f"❌ Chain {chain_id}에 대한 Individual Response Time 데이터를 찾을 수 없습니다.")
    
    def create_all_environment_comparisons(self, save_plot=True):
        """
        모든 체인에 대해 환경별 비교 플롯을 생성합니다.
        
        Args:
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        chain_ids = ['1', '3', '4', '5']
        
        print("\n🚀 환경별 성능 비교 분석 시작...")
        print("="*60)
        
        for chain_id in chain_ids:
            print(f"\n📊 Chain {chain_id} 분석 중...")
            self.create_overlay_comparison_for_chain(chain_id, save_plot)
            print("-" * 40)
        
        print("\n✅ 모든 환경별 비교 분석 완료!")
        print("📁 생성된 비교 플롯은 data/ 폴더에서 확인하세요.")
    
    def create_individual_task_comparisons(self, individual_data, chain_id, save_plot=True):
        """
        Individual task별로 환경간 비교 그래프를 생성합니다.
        
        Args:
            individual_data (dict): 환경별 individual response time 데이터
            chain_id (str): 체인 ID
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        # Chain별 task 이름 매핑
        chain_tasks = {
            '1': ['LIDAR_GRABBER', 'LOCALIZATION', 'EKF'],
            '3': ['sfm'],
            '4': ['lane_detection'], 
            '5': ['detection']
        }
        
        task_display_names = {
            'LIDAR_GRABBER': 'LiDAR Grabber',
            'LOCALIZATION': 'Localization',
            'EKF': 'EKF',
            'sfm': 'SFM',
            'lane': 'Lane Detection',
            'detection': 'Detection'
        }
        
        # 모든 환경에서 공통으로 존재하는 task들 찾기
        all_tasks = set()
        for env_name, df in individual_data.items():
            if df is not None and not df.empty:
                all_tasks.update(df['task_type'].unique())
        
        # 각 task별로 비교 그래프 생성
        for task_name in all_tasks:
            task_data_by_env = {}
            
            # 각 환경에서 해당 task 데이터 추출
            for env_name, df in individual_data.items():
                if df is not None and not df.empty:
                    task_df = df[df['task_type'] == task_name]
                    if not task_df.empty:
                        task_data_by_env[env_name] = task_df
            
            if len(task_data_by_env) >= 2:  # 최소 2개 환경에 데이터가 있을 때만 비교
                display_name = task_display_names.get(task_name, task_name)
                print(f"   📊 {display_name} 환경별 비교 생성 중...")
                self.create_task_environment_comparison(task_data_by_env, task_name, display_name, save_plot)
    
    def create_task_environment_comparison(self, task_data_by_env, task_name, display_name, save_plot=True):
        """
        특정 task의 환경별 response time 비교 그래프를 생성합니다.
        
        Args:
            task_data_by_env (dict): 환경별 task 데이터
            task_name (str): task 이름
            display_name (str): 표시용 task 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        plt.figure(figsize=(12, 8))
        
        # 환경별 데이터 준비
        env_names = list(task_data_by_env.keys())
        response_data = []
        labels = []
        colors = ['skyblue', 'lightcoral', 'lightgreen']
        
        for i, env_name in enumerate(env_names):
            df = task_data_by_env[env_name]
            response_times = df['response_time_ms'] if 'response_time_ms' in df.columns else df['response_time_us'] / 1000
            response_data.append(response_times)
            labels.append(f'{env_name.title()}\n(n={len(df)})')
        
        # 박스플롯 생성
        box_plot = plt.boxplot(response_data, labels=labels, patch_artist=True)
        
        # 색상 설정
        for patch, color in zip(box_plot['boxes'], colors[:len(response_data)]):
            patch.set_facecolor(color)
            patch.set_alpha(0.7)
        
        # 통계 정보 계산 및 표시
        stats_text = ""
        for i, (env_name, response_times) in enumerate(zip(env_names, response_data)):
            mean_val = response_times.mean()
            median_val = response_times.median()
            std_val = response_times.std()
            stats_text += f"{env_name.title()}: μ={mean_val:.2f}ms, Med={median_val:.2f}ms, σ={std_val:.2f}ms\n"
        
        plt.title(f'{display_name} Response Time - Environment Comparison', fontsize=16, fontweight='bold')
        plt.ylabel('Response Time (ms)', fontsize=12)
        plt.xlabel('Environment', fontsize=12)
        plt.grid(True, alpha=0.3)
        
        # 통계 정보를 텍스트로 추가
        plt.text(0.02, 0.98, stats_text.strip(), transform=plt.gca().transAxes, 
                verticalalignment='top', bbox=dict(boxstyle='round', facecolor='white', alpha=0.8))
        
        if save_plot:
            safe_filename = task_name.lower().replace('_', '-')
            filename = self.output_dir / f"{safe_filename}_environment_comparison.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"   ✅ 플롯 저장됨: {filename}")
        
        plt.show()
    
    def plot_e2e_time_series(self, df, chain_name="Unknown", save_plot=True):
        """
        E2E response time의 시계열 플롯을 그립니다.
        
        Args:
            df (pd.DataFrame): E2E response time 데이터
            chain_name (str): 체인 이름
            save_plot (bool): 플롯을 파일로 저장할지 여부
        """
        if df is None or df.empty:
            print("❌ 데이터가 없습니다.")
            return
        
        plt.figure(figsize=(16, 5))
        
        # PRODUCER_TASK_ID를 x축으로 사용
        x_data = df['PRODUCER_TASK_ID'] if 'PRODUCER_TASK_ID' in df.columns else range(len(df))
        y_data = df['e2e_response_time_us'] / 1000  # Convert to milliseconds
        
        plt.plot(x_data, y_data, linewidth=1, alpha=0.7, color='blue')
        plt.scatter(x_data, y_data, s=20, alpha=0.6, color='red')
        
        # 평균선 추가
        mean_val = y_data.mean()
        plt.axhline(mean_val, color='green', linestyle='--', linewidth=2, label=f'Mean: {mean_val:.1f} ms')
        
        plt.title(f'E2E Response Time Over Task IDs - {chain_name}', fontsize=16, fontweight='bold')
        plt.xlabel('Producer Task ID', fontsize=12)
        plt.ylabel('E2E Response Time (ms)', fontsize=12)
        plt.legend()
        plt.grid(True, alpha=0.3)
        
        if save_plot:
            filename = self.output_dir / f"e2e_time_series_{chain_name.lower().replace(' ', '_')}.png"
            plt.savefig(filename, dpi=300, bbox_inches='tight')
            print(f"✅ 플롯 저장됨: {filename}")
        
        #plt.show()
    
    def generate_summary_report(self, e2e_files=None, individual_files=None):
        """
        모든 데이터에 대한 종합 리포트를 생성합니다.
        
        Args:
            e2e_files (list): E2E 데이터 파일 리스트
            individual_files (list): 개별 태스크 데이터 파일 리스트
        """
        print("="*60)
        print("           CONTAINERIZED SYSTEM PERFORMANCE REPORT")
        print("="*60)
        
        if e2e_files:
            print("\n📊 E2E Response Time Analysis")
            print("-" * 40)
            for file in e2e_files:
                chain_name = file.replace('e2e_response_time_', '').replace('.txt', '').replace('_', ' ').title()
                df = self.load_e2e_response_data(file)
                if df is not None:
                    self.plot_e2e_response_time_histogram(df, chain_name)
                    self.plot_e2e_time_series(df, chain_name)
        
        if individual_files:
            print("\n📊 Individual Task Analysis")
            print("-" * 40)
            for file in individual_files:
                chain_name = file.replace('response_time_', '').replace('.txt', '').replace('_', ' ').title()
                df = self.load_individual_response_data(file)
                if df is not None:
                    self.plot_individual_task_timeline(df, chain_name)
                    self.plot_task_response_comparison(df)


def main():
    """메인 함수 - 사용 예제"""
    
    # 분석기 인스턴스 생성
    analyzer = ContainerDataAnalyzer()
    
    # 파일 리스트 정의 (실제 파일명에 맞게 수정하세요)
    e2e_files = [
        'e2e_response_time_chain_1.txt',
        'e2e_response_time_chain_3.txt',
        'e2e_response_time_chain_4.txt', 
        'e2e_response_time_chain_5.txt'
    ]
    
    individual_files = [
        'response_time_chain_1.txt',
        'response_time_chain_2.txt',
        'response_time_chain_3.txt'
    ]
    
    # 존재하는 파일만 필터링
    existing_e2e_files = []
    existing_individual_files = []
    
    for file in e2e_files:
        if os.path.exists(file):
            existing_e2e_files.append(file)
    
    for file in individual_files:
        if os.path.exists(file):
            existing_individual_files.append(file)
    
    # 종합 리포트 생성
    analyzer.generate_summary_report(existing_e2e_files, existing_individual_files)
    
    print("\n✅ 분석 완료!")


if __name__ == "__main__":
    main()
