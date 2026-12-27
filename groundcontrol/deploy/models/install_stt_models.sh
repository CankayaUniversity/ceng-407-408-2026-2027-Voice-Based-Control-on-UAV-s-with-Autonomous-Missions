#!/usr/bin/env bash
# Interactive Whisper STT model downloader for QGroundControl (Linux & macOS).
# Downloads selected GGML models from HuggingFace into SttModelResolver's
# OS application data directory (AppLocalDataLocation/models/stt).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
MANIFEST_PATH=""
for _candidate in \
    "${SCRIPT_DIR}/stt_models.json" \
    "${SCRIPT_DIR}/../share/qgroundcontrol/models/stt_models.json" \
    "/usr/share/qgroundcontrol/models/stt_models.json"; do
    if [[ -f "${_candidate}" ]]; then
        MANIFEST_PATH="${_candidate}"
        break
    fi
done
HF_HEALTH_URL="https://huggingface.co"

DEST_DIR=""
FORCE_DOWNLOAD=0
LIST_ONLY=0
USE_GUI=1
declare -a REQUESTED_IDS=()

declare -a MODEL_IDS=()
declare -a MODEL_NAMES=()
declare -a MODEL_SIZES=()
declare -a MODEL_FILES=()
declare -a MODEL_URLS=()
declare -a MODEL_DEFAULTS=()

usage() {
    cat <<'EOF'
Usage: install_stt_models.sh [options]

Options:
  --list              List available Whisper STT models and exit.
  --model <id>        Download a specific model ID (repeatable, skips interactive UI).
  --dest <dir>        Override target directory (default: QGC AppLocalDataLocation/models/stt).
  --manifest <path>   Path to stt_models.json (default: alongside this script).
  --force             Re-download even if the model file already exists.
  --no-gui            Force terminal menu instead of native GUI dialogs.
  -h, --help          Show this help message.
EOF
}

resolve_default_dest() {
    case "$(uname -s)" in
        Darwin)
            echo "${HOME}/Library/Application Support/QGroundControl/QGroundControl/models/stt"
            ;;
        *)
            echo "${XDG_DATA_HOME:-${HOME}/.local/share}/QGroundControl/QGroundControl/models/stt"
            ;;
    esac
}

show_notice() {
    local title="$1"
    local message="$2"
    echo "[${title}] ${message}" >&2
    if [[ "${USE_GUI}" -eq 0 ]]; then
        return 0
    fi
    if [[ "$(uname -s)" == "Darwin" ]] && command -v osascript >/dev/null 2>&1; then
        osascript -e "display alert \"${title}\" message \"${message}\" as warning" >/dev/null 2>&1 || true
    elif [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
        if command -v zenity >/dev/null 2>&1; then
            zenity --warning --title="${title}" --text="${message}" --width=420 >/dev/null 2>&1 || true
        elif command -v kdialog >/dev/null 2>&1; then
            kdialog --sorry "${message}" --title "${title}" >/dev/null 2>&1 || true
        fi
    fi
}

load_embedded_catalog() {
    local entries=(
        "whisper-small-q5_1|Whisper Small (Quantized Q5_1, Multilingual EN/TR)|190|ggml-small-q5_1.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin|true"
        "whisper-small|Whisper Small (Full FP16, Multilingual EN/TR)|488|ggml-small.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin|false"
        "whisper-medium-q5_0|Whisper Medium (Quantized Q5_0, Multilingual EN/TR)|539|ggml-medium-q5_0.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium-q5_0.bin|false"
        "whisper-medium|Whisper Medium (Full FP16, Multilingual EN/TR)|1534|ggml-medium.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.bin|false"
        "whisper-large-v3-turbo-q5_0|Whisper Large v3 Turbo (Quantized Q5_0, Multilingual EN/TR)|574|ggml-large-v3-turbo-q5_0.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin|false"
        "whisper-large-v3-turbo|Whisper Large v3 Turbo (Full FP16, Multilingual EN/TR)|1625|ggml-large-v3-turbo.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo.bin|false"
        "whisper-large-v3-q5_0|Whisper Large v3 (Quantized Q5_0, Multilingual EN/TR)|1081|ggml-large-v3-q5_0.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-q5_0.bin|false"
        "whisper-large-v3|Whisper Large v3 (Full FP16, Multilingual EN/TR)|3095|ggml-large-v3.bin|https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3.bin|false"
        "whisper-large-v3-turkish-q5_0|Whisper Large v3 Turkish (Quantized Q5_0, TR)|1081|ggml-whisper-large-v3-turkish-general-q5_0.bin|https://huggingface.co/JoaoZaokk/whisper-large-v3-turkish-general-ggml/resolve/main/ggml-whisper-large-v3-turkish-general-q5_0.bin|false"
        "whisper-large-v3-turkish-q8_0|Whisper Large v3 Turkish (Quantized Q8_0, TR)|1657|ggml-whisper-large-v3-turkish-general-q8_0.bin|https://huggingface.co/JoaoZaokk/whisper-large-v3-turkish-general-ggml/resolve/main/ggml-whisper-large-v3-turkish-general-q8_0.bin|false"
    )
    local row id name size file url rec
    for row in "${entries[@]}"; do
        IFS='|' read -r id name size file url rec <<<"${row}"
        MODEL_IDS+=("${id}")
        MODEL_NAMES+=("${name}")
        MODEL_SIZES+=("${size}")
        MODEL_FILES+=("${file}")
        MODEL_URLS+=("${url}")
        MODEL_DEFAULTS+=("${rec}")
    done
}

load_catalog() {
    if [[ -f "${MANIFEST_PATH}" ]] && command -v python3 >/dev/null 2>&1; then
        local row id name size file url rec
        while IFS='|' read -r id name size file url rec; do
            [[ -z "${id}" ]] && continue
            MODEL_IDS+=("${id}")
            MODEL_NAMES+=("${name}")
            MODEL_SIZES+=("${size}")
            MODEL_FILES+=("${file}")
            MODEL_URLS+=("${url}")
            MODEL_DEFAULTS+=("${rec}")
        done < <(python3 - "${MANIFEST_PATH}" <<'PY'
import json, sys
with open(sys.argv[1], "r", encoding="utf-8") as fh:
    data = json.load(fh)
for m in data.get("models", []):
    rec = "true" if m.get("recommended") else "false"
    print(f"{m['id']}|{m['name']}|{m['size_mb']}|{m['filename']}|{m['url']}|{rec}")
PY
        )
    else
        load_embedded_catalog
    fi
}

print_catalog() {
    local i
    printf "%-32s %-8s %s\n" "MODEL ID" "SIZE" "DESCRIPTION"
    printf "%-32s %-8s %s\n" "--------" "----" "-----------"
    for i in "${!MODEL_IDS[@]}"; do
        printf "%-32s %5s MB  %s\n" "${MODEL_IDS[$i]}" "${MODEL_SIZES[$i]}" "${MODEL_NAMES[$i]}"
    done
}

check_internet() {
    if ! command -v curl >/dev/null 2>&1; then
        show_notice "Missing Tool" "curl is required to download models from HuggingFace."
        return 1
    fi
    if ! curl -fsI --connect-timeout 8 --max-time 15 "${HF_HEALTH_URL}" >/dev/null 2>&1; then
        show_notice "No Internet Connection" \
            "Cannot reach huggingface.co. Connect to the internet and re-run this installer, or copy GGML .bin files manually into: ${DEST_DIR}"
        return 1
    fi
    return 0
}

select_models_macos() {
    local items=""
    local i label
    for i in "${!MODEL_IDS[@]}"; do
        label="${MODEL_IDS[$i]} — ${MODEL_NAMES[$i]} (~${MODEL_SIZES[$i]} MB)"
        if [[ -n "${items}" ]]; then
            items+=", "
        fi
        items+="\"${label}\""
    done
    local chosen
    chosen="$(osascript -e "choose from list {${items}} with title \"QGroundControl STT Model Installer\" with prompt \"Select Whisper models to download from HuggingFace (hold Cmd for multiple):\" default items {\"${MODEL_IDS[0]} — ${MODEL_NAMES[0]} (~${MODEL_SIZES[0]} MB)\"} with multiple selections allowed" 2>/dev/null || true)"
    if [[ -z "${chosen}" || "${chosen}" == "false" ]]; then
        return 0
    fi
    local entry id
    IFS=',' read -ra selected_entries <<<"${chosen}"
    for entry in "${selected_entries[@]}"; do
        id="$(echo "${entry}" | sed -E 's/^[[:space:]]+//; s/[[:space:]]+—.*$//')"
        [[ -n "${id}" ]] && REQUESTED_IDS+=("${id}")
    done
}

select_models_linux_gui() {
    local args=(--list --checklist --title="QGroundControl STT Model Installer"
        --text="Select Whisper models to download from HuggingFace:"
        --width=720 --height=420 --separator=$'\n'
        --column="Select" --column="ID" --column="Model" --column="Size (MB)")
    local i checked
    for i in "${!MODEL_IDS[@]}"; do
        checked="FALSE"
        [[ "${MODEL_DEFAULTS[$i]}" == "true" ]] && checked="TRUE"
        args+=("${checked}" "${MODEL_IDS[$i]}" "${MODEL_NAMES[$i]}" "${MODEL_SIZES[$i]}")
    done
    local chosen
    chosen="$(zenity "${args[@]}" 2>/dev/null || true)"
    local id
    while IFS= read -r id; do
        [[ -n "${id}" ]] && REQUESTED_IDS+=("${id}")
    done <<<"${chosen}"
}

select_models_cli() {
    echo "Available Whisper STT models (destination: ${DEST_DIR}):"
    echo ""
    local i marker
    for i in "${!MODEL_IDS[@]}"; do
        marker=""
        [[ "${MODEL_DEFAULTS[$i]}" == "true" ]] && marker=" [recommended]"
        printf "  %2d) %-58s (%s MB)%s\n" "$((i + 1))" "${MODEL_NAMES[$i]}" "${MODEL_SIZES[$i]}" "${marker}"
    done
    echo ""
    read -r -p "Enter model numbers separated by spaces (or press Enter to cancel): " selection
    [[ -z "${selection}" ]] && return 0

    local token idx
    for token in ${selection}; do
        if [[ "${token}" =~ ^[0-9]+$ ]]; then
            idx=$((token - 1))
            if [[ "${idx}" -ge 0 && "${idx}" -lt "${#MODEL_IDS[@]}" ]]; then
                REQUESTED_IDS+=("${MODEL_IDS[$idx]}")
            else
                echo "Warning: ignoring out-of-range selection '${token}'." >&2
            fi
        fi
    done
}

select_models_interactive() {
    if [[ "${USE_GUI}" -eq 1 ]]; then
        if [[ "$(uname -s)" == "Darwin" ]] && command -v osascript >/dev/null 2>&1; then
            select_models_macos
            return 0
        elif [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] && command -v zenity >/dev/null 2>&1; then
            select_models_linux_gui
            return 0
        fi
    fi
    select_models_cli
}

find_model_index() {
    local target_id="$1"
    local i
    for i in "${!MODEL_IDS[@]}"; do
        if [[ "${MODEL_IDS[$i]}" == "${target_id}" ]]; then
            echo "${i}"
            return 0
        fi
    done
    return 1
}

download_model_by_index() {
    local idx="$1"
    local name="${MODEL_NAMES[$idx]}"
    local filename="${MODEL_FILES[$idx]}"
    local url="${MODEL_URLS[$idx]}"
    local target="${DEST_DIR}/${filename}"
    local tmp_part="${target}.part"

    if [[ -s "${target}" && "${FORCE_DOWNLOAD}" -eq 0 ]]; then
        echo "Skipping ${filename} (already exists at ${target})."
        return 0
    fi

    echo "Downloading ${name} -> ${target}"
    rm -f "${tmp_part}"
    if curl -fL --retry 3 --retry-delay 2 --connect-timeout 15 --progress-bar -o "${tmp_part}" "${url}"; then
        if [[ -s "${tmp_part}" ]]; then
            mv -f "${tmp_part}" "${target}"
            echo "Installed ${filename}."
            return 0
        fi
    fi

    rm -f "${tmp_part}"
    show_notice "Download Failed" "Failed to download ${filename} from HuggingFace. Check your connection and try again."
    return 1
}

parse_args() {
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --list)
                LIST_ONLY=1
                shift
                ;;
            --model)
                [[ $# -lt 2 ]] && { echo "Error: --model requires a value." >&2; exit 2; }
                REQUESTED_IDS+=("$2")
                shift 2
                ;;
            --dest)
                [[ $# -lt 2 ]] && { echo "Error: --dest requires a value." >&2; exit 2; }
                DEST_DIR="$2"
                shift 2
                ;;
            --manifest)
                [[ $# -lt 2 ]] && { echo "Error: --manifest requires a value." >&2; exit 2; }
                MANIFEST_PATH="$2"
                shift 2
                ;;
            --force)
                FORCE_DOWNLOAD=1
                shift
                ;;
            --no-gui)
                USE_GUI=0
                shift
                ;;
            -h|--help)
                usage
                exit 0
                ;;
            *)
                echo "Error: unknown option '$1'." >&2
                usage >&2
                exit 2
                ;;
        esac
    done
}

main() {
    parse_args "$@"
    [[ -z "${DEST_DIR}" ]] && DEST_DIR="$(resolve_default_dest)"

    load_catalog
    if [[ "${LIST_ONLY}" -eq 1 ]]; then
        print_catalog
        exit 0
    fi

    if [[ "${#REQUESTED_IDS[@]}" -eq 0 ]]; then
        select_models_interactive
    fi

    if [[ "${#REQUESTED_IDS[@]}" -eq 0 ]]; then
        echo "No models selected. Exiting."
        exit 0
    fi

    check_internet || exit 1
    mkdir -p "${DEST_DIR}"

    local failures=0
    local model_id idx
    for model_id in "${REQUESTED_IDS[@]}"; do
        if ! idx="$(find_model_index "${model_id}")"; then
            echo "Error: unknown model ID '${model_id}'. Run with --list to see valid IDs." >&2
            failures=$((failures + 1))
            continue
        fi
        download_model_by_index "${idx}" || failures=$((failures + 1))
    done

    if [[ "${failures}" -gt 0 ]]; then
        echo "Completed with ${failures} failed download(s)." >&2
        exit 1
    fi

    echo "All selected STT models installed into: ${DEST_DIR}"
}

main "$@"
