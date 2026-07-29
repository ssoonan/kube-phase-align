# Legacy and comparison hooks

The code in this directory is not part of the proposed task-level
`clock_nanosleep()` interposition path. It is retained to reproduce the
container-level comparison and to document earlier prototypes.

| File | Status | Reason retained |
|---|---|---|
| `oci_hook_main.c` | Buildable comparison | Reproduces the OCI `startContainer` alignment baseline |
| `libphase_hook_main.c` | Abandoned prototype | Records the earlier attempt to align at `__libc_start_main()` |
| `test_main_hook.c` | Prototype test | Test program for the abandoned main-function interposer |

## Build and select the comparison hook

Run the build command from the repository root:

```bash
make -C phase-system/hooks legacy-oci-hook
```

The NRI image includes the resulting binary so that comparison experiments
remain reproducible. It is used only when
`PHASE_HOOK_MODE=oci-hook`; the default and proposed mode is `ld-preload`.

For a complete comparison run, use the repository-level experiment runner:

```bash
./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp \
  --mode phase --hook-mode oci-hook
```

`libphase_hook_main.c` depends on the removed `phase_client.h` interface and is
not a supported build target. It remains reference-only. See the
[Phase system guide](../../README.md) for the active implementation and the
rationale for the task-level hook point.
