#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
OVERLAY_DIR="${REPO_ROOT}/overlay"

PORT_PATHS=(
  "Silicon/Samsung/S5E5433Pkg"
  "Platforms/Samsung/gts210wifiPkg"
  "Resources/Configs/gts210wifi.toml"
  "Silicium-ACPI/Silicon/Samsung/S5E5433"
  "Silicium-ACPI/Platforms/Samsung/gts210wifi"
)

usage() {
  echo "Usage: $0 {apply|pull} [Mu-Silicium-dir]" >&2
  echo "  apply  Copy overlay/ into the Mu-Silicium checkout (default: ./Mu-Silicium)" >&2
  echo "  pull   Copy the 5 SM-T810 port paths from Mu-Silicium back into overlay/" >&2
  exit 1
}

if [[ $# -lt 1 || $# -gt 2 ]]; then
  usage
fi

MODE="$1"
MU_DIR="${2:-${REPO_ROOT}/Mu-Silicium}"

if [[ ! -d "${MU_DIR}" ]]; then
  echo "Error: Mu-Silicium directory not found: ${MU_DIR}" >&2
  exit 1
fi

copy_path() {
  local src="$1"
  local dst="$2"

  if [[ -d "${src}" ]]; then
    mkdir -p "${dst}"
    if command -v rsync >/dev/null 2>&1; then
      rsync -a \
        --exclude='__pycache__/' \
        --exclude='*.pyc' \
        --exclude='*.pyo' \
        --exclude='*.zip' \
        --exclude='*.log' \
        "${src}/" "${dst}/"
    else
      cp -a "${src}/." "${dst}/"
      find "${dst}" -type d -name '__pycache__' -exec rm -rf {} + 2>/dev/null || true
      find "${dst}" -type f \( -name '*.pyc' -o -name '*.pyo' -o -name '*.zip' -o -name '*.log' \) -delete 2>/dev/null || true
    fi
  elif [[ -f "${src}" ]]; then
    mkdir -p "$(dirname "${dst}")"
    cp -a "${src}" "${dst}"
  else
    echo "Error: source path not found: ${src}" >&2
    exit 1
  fi
}

case "${MODE}" in
  apply)
    for rel in "${PORT_PATHS[@]}"; do
      copy_path "${OVERLAY_DIR}/${rel}" "${MU_DIR}/${rel}"
    done
    echo "Applied overlay from ${OVERLAY_DIR} -> ${MU_DIR}"
    ;;
  pull)
    for rel in "${PORT_PATHS[@]}"; do
      copy_path "${MU_DIR}/${rel}" "${OVERLAY_DIR}/${rel}"
    done
    file_count="$(find "${OVERLAY_DIR}" -type f | wc -l)"
    echo "Pulled ${file_count} port files from ${MU_DIR} -> ${OVERLAY_DIR}"
    ;;
  *)
    usage
    ;;
esac
