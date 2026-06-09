#!/usr/bin/env bash
set -euo pipefail

mkdir -p output

configs=(
  os_0_mlq_paging
  os_1_mlq_paging
  os_1_mlq_paging_small_1K
  os_1_mlq_paging_small_4K
  os_1_singleCPU_mlq
  os_1_singleCPU_mlq_paging
  os_2_mlq_paging
  os_2_singleCPU_mlq_paging
  sched
  sched_0
  sched_1
  os_sc
  os_syscall
  os_syscall_list
)

for cfg in "${configs[@]}"; do
  echo "Running ${cfg}..."
  ./os "${cfg}" > "output/${cfg}.output"
done

echo "All outputs are saved in output/*.output"
