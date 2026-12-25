#!/usr/bin/env bash
cd "$(dirname "$0")"
jank=${JANK:-jank}
for t in leftover hang; do
  echo "--- $t"
  timeout -k 2 20 "$jank" --module-path . run-main $t 2>&1 </dev/null | grep -E '^(broken|unrelated|another|valid)|error:'  | cut -c1-160 | head -12
  echo "exit ${PIPESTATUS[0]}"
done
