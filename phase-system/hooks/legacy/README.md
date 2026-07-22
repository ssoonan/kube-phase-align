# Legacy and comparison hooks

이 디렉터리의 코드는 현재 제안 방식인 `clock_nanosleep` library
interposition 경로가 아니다.

| 파일 | 상태 | 보존 이유 |
|---|---|---|
| `oci_hook_main.c` | 비교군, 빌드 가능 | 논문의 container-level `startContainer` hook 결과 재현 |
| `libphase_hook_main.c` | 중단된 prototype | `__libc_start_main`에서 정렬하려던 과거 설계 기록 |
| `test_main_hook.c` | 중단된 prototype test | 위 main interposition 실험의 테스트 프로그램 |

OCI 비교 hook은 다음처럼 명시적으로만 빌드한다.

```bash
make -C phase-system/hooks legacy-oci-hook
```

NRI 이미지에는 비교 실험 재현을 위해 이 binary도 포함된다. K8s에서
`PHASE_HOOK_MODE=oci-hook`을 선택해야만 사용되며 기본값은
`ld-preload`다.

`libphase_hook_main.c`는 당시 사용하던 `phase_client.h`가 현재 트리에
없으며 지원 대상도 아니다. 참고용으로만 남겨 둔다.
