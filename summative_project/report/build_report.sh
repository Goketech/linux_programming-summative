#!/usr/bin/env bash
# build_report.sh - regenerate report/Summative_Project_Report.pdf and .docx
# Uses a local pandoc + xelatex if available, otherwise the pandoc/latex
# Docker image (amd64; works on Apple Silicon through emulation).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
python3 report/gen_report.py
ARGS=(report/_build/report.md --from markdown+pipe_tables+fenced_code_attributes
      --pdf-engine=xelatex --listings -H report/header.tex --toc
      --resource-path=report/_build)
if command -v pandoc >/dev/null && command -v xelatex >/dev/null; then
    PANDOC=(pandoc)
else
    PANDOC=(docker run --rm --platform linux/amd64 -v "$ROOT":/data -w /data pandoc/latex:3.5)
fi
"${PANDOC[@]}" "${ARGS[@]}" -o report/Summative_Project_Report.pdf
"${PANDOC[@]}" report/_build/report.md --from markdown+pipe_tables+fenced_code_attributes \
     --toc --resource-path=report/_build -o report/Summative_Project_Report.docx
ls -l report/Summative_Project_Report.pdf report/Summative_Project_Report.docx
