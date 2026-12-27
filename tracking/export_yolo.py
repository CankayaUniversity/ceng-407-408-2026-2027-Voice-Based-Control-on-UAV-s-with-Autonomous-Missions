#!/usr/bin/env python3
"""Export the YOLO11n model to ONNX and save its class list.

Usage:
    ~/venvs/yolo/bin/python tracking/export_yolo.py [--output-dir DIR]
"""

import argparse
import os
import shutil
import sys
import tempfile
from pathlib import Path

MODEL_NAME = "yolo11n"
IMAGE_SIZE = 640
OPSET = 17
DEFAULT_OUTPUT_DIR = Path(__file__).resolve().parents[2] / "gcs/groundcontrol/models/tracking"


def export_model(work_dir: Path) -> tuple[Path, list[str]]:
    """Download and export the model inside work_dir; return the ONNX path and class names."""
    # Ultralytics reads these variables at import time.
    os.environ["YOLO_CONFIG_DIR"] = str(work_dir)
    os.environ["YOLO_AUTOINSTALL"] = "false"
    from ultralytics import YOLO, settings

    settings.update({"sync": False})  # do not send usage data

    model = YOLO(work_dir / f"{MODEL_NAME}.pt")  # downloaded if missing
    onnx_path = model.export(
        format="onnx", imgsz=IMAGE_SIZE, batch=1, dynamic=False, nms=False, opset=OPSET, simplify=True, device="cpu"
    )
    return Path(onnx_path), [model.names[i] for i in range(len(model.names))]


def check_model(onnx_path: Path, class_count: int) -> None:
    """Load the model in ONNX Runtime, run it on a blank frame and verify the shapes."""
    import numpy as np
    import onnxruntime as ort

    session = ort.InferenceSession(str(onnx_path), providers=["CPUExecutionProvider"])
    model_input = session.get_inputs()[0]
    expected_input = [1, 3, IMAGE_SIZE, IMAGE_SIZE]
    if model_input.shape != expected_input:
        raise RuntimeError(f"Unexpected input shape: {model_input.shape}, expected: {expected_input}")

    output = session.run(None, {model_input.name: np.zeros(expected_input, dtype=np.float32)})[0]
    # Total candidate boxes over the grids with strides 8, 16 and 32
    candidates = sum((IMAGE_SIZE // stride) ** 2 for stride in (8, 16, 32))
    expected_output = (1, 4 + class_count, candidates)
    if output.shape != expected_output:
        raise RuntimeError(f"Unexpected output shape: {output.shape}, expected: {expected_output}")

    print(f"Check passed: input {tuple(expected_input)}, output {output.shape}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Export the YOLO11n model to ONNX.")
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT_DIR)
    output_dir = parser.parse_args().output_dir.resolve()

    # Require an existing parent so a wrong path does not create a new directory tree.
    if not output_dir.parent.is_dir():
        print(f"Error: parent directory does not exist: {output_dir.parent}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="yolo-export-") as temp:
        onnx_path, names = export_model(Path(temp))
        check_model(onnx_path, len(names))

        # Outputs are copied into place only after the check passes.
        output_dir.mkdir(exist_ok=True)
        model_file = output_dir / f"{MODEL_NAME}.onnx"
        labels_file = output_dir / f"{MODEL_NAME}.labels.txt"
        shutil.copyfile(onnx_path, model_file)
        labels_file.write_text("\n".join(names) + "\n", encoding="utf-8")

    print(f"Model:  {model_file}")
    print(f"Labels: {labels_file} ({len(names)} classes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
