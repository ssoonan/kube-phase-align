# 2. python code로 LOP 로직 구현
# Input task set 정리

# WATERS 2019 Task set
## Name={Predecessors/Successors/Period/Read Offset/Write Offset}
## Lidar={-/[Loc]/33/0/7.8}
## Loc={[Lidar,CAN]/[EKF]/400/0/14.1}
## EKF={[Loc]/[Planner]/15/0/2.7}
## CAN={-/[Loc]/10/0/0.5}
## SFM={-/[Planner]/33/0/4.7}
## Lane={-/[Planner]/66/0/5.5}
## Detection={-/[Planner]/200/0/6.7}
## Planner={[EKF,SFM,Lane,Detection]/[DASM]/15/0/7.5}
## DASM={[Planner]/[-]/5/0/1}

WATERS_2019={
    "Lidar": {
        "prev_task":[],
        "next_task":["Loc"],
        "period":33,
        "read_offset":0,
        "write_offset":8.5
    },
    "Loc": {
        "prev_task":["Lidar","CAN"],
        "next_task":["EKF"],
        "period":400,
        "read_offset":0,
        "write_offset":14.7
    },
    "EKF": {
        "prev_task":["Loc"],
        "next_task":["Planner"],
        "period":15,
        "read_offset":0,
        "write_offset":3.4
    },
    "CAN": {
        "prev_task":[],
        "next_task":["Loc"],
        "period":10,
        "read_offset":0,
        "write_offset":1.2
    },
    "SFM": {
        "prev_task":[],
        "next_task":["Planner"],
        "period":33,
        "read_offset":0,
        "write_offset":5.5
    },
    "Lane": {
        "prev_task":[],
        "next_task":["Planner"],
        "period":66,
        "read_offset":0,
        "write_offset":6.3
    },
    "Detection": {
        "prev_task":[],
        "next_task":["Planner"],
        "period":200,
        "read_offset":0,
        "write_offset":7.5
    },
    "Planner": {
        "prev_task":["EKF","SFM","Lane","Detection"],
        "next_task":["DASM"],
        "period":15,
        "read_offset":0,
        "write_offset":8.0
    },
    "DASM": {
        "prev_task":["Planner"],
        "next_task":[],
        "period":5,
        "read_offset":0,
        "write_offset":1.8
    }
}

# Chain 정보 추출 함수: find_all_chains
# Input: task_set (딕셔너리)
# Output: chains (list of lists, [[], ...,[]])
def find_all_chains(task_set): 
        # 선행 태스크가 없는 태스크들을 시작점(Source)으로 식별
        sources = [t for t, info in task_set.items() if not info['prev_task']]
        chains = []

        def dfs(current_task, current_path): #dfs를 사용해서 모든 체인 탐색
            # 후행 태스크가 없으면 Chain 종료
            if not task_set[current_task]['next_task']:
                chains.append(current_path)
                return
            
            for next_t in task_set[current_task]['next_task']:
                dfs(next_t, current_path + [next_t])

        for source in sources:
            dfs(source, [source])
        return chains

def calculate_phase_value(task_set, ref_task, target_task, chain, ref_phase, C_LO):
    # ref_task로부터 target_task까지의 위상값 계산
    try:
        i = chain.index(ref_task)
        j = chain.index(target_task)
    except ValueError:
        return None # 해당 체인에 태스크가 없음

    T_i = task_set[ref_task]['period']
    T_j = task_set[target_task]['period']
    
    sum_offsets = 0
        
    # Case 1: Target is downstream (j > i)
    if j > i:
        # Sum m=i to j-1
        for m in range(i, j):
            curr_t = chain[m]
            next_t = chain[m+1]
            o_wr = task_set[curr_t]['write_offset']
            o_rd = task_set[next_t]['read_offset']
            sum_offsets += (o_wr - o_rd)
            
        raw_phase = ref_phase + (C_LO * T_i) + sum_offsets
            
    # Case 2: Target is upstream (j < i)
    elif j < i:
        # Sum m=j to i-1
        for m in range(j, i):
            curr_t = chain[m]
            next_t = chain[m+1]
            o_wr = task_set[curr_t]['write_offset']
            o_rd = task_set[next_t]['read_offset']
            sum_offsets += (o_wr - o_rd)
            
        raw_phase = ref_phase + (C_LO * T_i) - sum_offsets

    # Case 3: Same task
    else:
        raw_phase = ref_phase
    
    # Modulo to get final phase value
    # 소수점 둘째 자리까지 반올림
    # 주기(T_j)는 자연수, raw_phase는 소수점 둘째 자리까지 표기된 실수이므로, 실제로 소수점 셋째 자리 이상은 없음
    # 따라서 python 연산 오류 방지를 위해 반올림 처리
    return round(raw_phase % T_j, 2)


def get_best_item(data):
    # 1. 데이터 집계 (setdefault 활용)
    # 각 원소(k)가 등장한 위치(idx)들을 리스트로 모읍니다.
    index_map = {}
    for row in data:
        for idx, item in enumerate(row):
            index_map.setdefault(item, []).append(idx)
    #print(f"[Debug] Index Map: {index_map}")
    
    # 2. 최적 원소 찾기 (max의 key 활용)
    # 우선순위: (빈도수, 평균 인덱스)
    # 튜플 비교: 첫 번째 값이 같으면 두 번째 값을 비교함
    return max(index_map, key=lambda k: (
        len(index_map[k]), # 빈도수 (Count)
        sum(index_map[k])  # 인덱스 합계 (Sum of Indices)
    ))


# WATERS_2019 task set의 각 task에 대한 phase 값 도출(LOP 사용)
# Input: Task_set (딕셔너리)(e.g., WATERS_2019)
# Output: phase_dict (딕셔너리) {Task: phase_value}
def derive_phases_by_LOP(task_set):
    # 1. Task set에서 모든 Chain 추출
    chains = find_all_chains(task_set) # chains: list of lists

    # 2. 각 Chain에서 최적 참조 Task 및 위상값 도출
    ref_task = get_best_item(chains)
    ref_phase = 0  # 기준 위상값은 0으로 설정
    C_LO = 0       # 기준 C_LO 값은 0으로 설정

    # 3. chain을 기준으로, 각 task의 위상값 계산
    phase_dict_by_chain = [] # 각 체인별 위상값 딕셔너리 리스트, 한 체인당 하나의 딕셔너리가 list안에 저장됨
    for chain in chains:
        phase_dict = {}
        for task in chain:
            phase_value = calculate_phase_value(task_set, ref_task, task, chain, ref_phase, C_LO)
            phase_dict[task] = phase_value
        phase_dict_by_chain.append(phase_dict)

    # 4. 각 task에 대해, 여러 chain에서 도출된 위상값들이 같지 않으면 Error 처리, 같다면 그 값을 최종 위상값으로 채택
    final_phase_dict = {}
    for task in task_set.keys():
        phase_values = []
        for phase_dict in phase_dict_by_chain:
            if task in phase_dict:
                phase_values.append(phase_dict[task])
        # 모든 chain에서 동일한 위상값인지 확인
        if all(pv == phase_values[0] for pv in phase_values):
            final_phase_dict[task] = phase_values[0]
        else:
            raise ValueError(f"Inconsistent phase values for task {task}: {phase_values}")
    return final_phase_dict


result = derive_phases_by_LOP(WATERS_2019)
print('result:', result)