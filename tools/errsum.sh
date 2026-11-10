#!/bin/sh
# Summarize compiler errors from a make log: first error location per message.
# usage: make -k 2>&1 | tools/errsum.sh [N]
grep -E '^[^ ]+:[0-9]+:([0-9]+:)? (fatal )?error: ' | sed -E 's|^/home/claude/axwin/||' |
  awk -F': (fatal )?error: ' '{ if (!($2 in seen)) { seen[$2]=$1; order[++n]=$2 } cnt[$2]++ }
       END { for (i=1;i<=n;i++) printf "%5d  %s\n       at %s\n", cnt[order[i]], order[i], seen[order[i]] }' |
  head -n $(( ${1:-40} * 2 ))
