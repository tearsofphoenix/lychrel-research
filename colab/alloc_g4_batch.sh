#!/usr/bin/env bash
set -u
WAVE="${1:-1}"
ROUNDS="${2:-3}"
SLEEP_SEC="${3:-15}"
SESSION="lychrel-gpu"

# Priority order: G4 (RTX PRO 6000 96GB) -> H100 (80GB) -> A100 (high-mem) -> A100
SPECS=(
  "G4|--gpu G4"
  "H100|--gpu H100"
  "A100-HM|--gpu A100 --high-mem"
  "A100|--gpu A100"
)

for ((r=1; r<=ROUNDS; r++)); do
  for idx in "${!SPECS[@]}"; do
    IFS='|' read -r LABEL FLAGS <<< "${SPECS[$idx]}"
    echo "[$(date '+%H:%M:%S')] Wave $WAVE Round $r/$ROUNDS: trying $LABEL ($FLAGS)..."
    # shellcheck disable=SC2086
    if COLAB_CLI_ASSIGN_RETRIES=0 colab new $FLAGS -s "$SESSION"; then
      echo "[$(date '+%H:%M:%S')] SUCCESS! Allocated $LABEL as session '$SESSION'!"
      echo "$LABEL" > /tmp/lychrel_allocated_gpu.txt
      exit 0
    fi
    if ! (( r == ROUNDS && idx == ${#SPECS[@]} - 1 )); then
      echo "[$(date '+%H:%M:%S')] $LABEL unavailable. Sleeping ${SLEEP_SEC}s..."
      sleep "$SLEEP_SEC"
    fi
  done
done
echo "[$(date '+%H:%M:%S')] Wave $WAVE finished ($ROUNDS rounds across G4/H100/A100, none available)."
exit 2
