#!/usr/bin/env python3
"""Trains the model, and saves it as runs/<name>/luca.tflite, ready for the ESP32.

  4_train.py <name> [--steps 30000]   run it again with the same name to train it further
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

import yaml

HERE = Path(__file__).parent


def main():
    p = argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--steps", type=int, default=30000)
    p.add_argument("--negative-weight", type=float, default=20, help="higher: fewer false wakes, more missed calls")
    a = p.parse_args()
    run = HERE / "runs" / a.name
    run.mkdir(parents=True, exist_ok=True)

    def data(path, truth, sampling, cut="random"):
        return {"features_dir": str(HERE / "data" / path), "sampling_weight": sampling, "penalty_weight": 1.0,
                "truth": truth, "truncation_strategy": cut, "type": "mmap"}

    mine = [data("features/mine", True, 1.0, "truncate_start")] if (HERE / "data/features/mine").exists() else []
    config = {
        "window_step_ms": 10,
        "train_dir": str(run / "model"),
        "features": mine + [
            data("features/name", True, 4.0, "truncate_start"),
            data("features/near", False, 4.0, "truncate_start"),
            data("negative/speech", False, 10.0),
            data("negative/dinner_party", False, 10.0),
            data("negative/no_speech", False, 5.0),
            data("negative/dinner_party_eval", False, 0.0, "split"),  # never trained on
        ],
        "training_steps": [a.steps * 2 // 3, a.steps - a.steps * 2 // 3],
        "learning_rates": [0.001, 0.0002],
        "positive_class_weight": [1],
        "negative_class_weight": [a.negative_weight],
        "batch_size": 128,
        "time_mask_max_size": [0], "time_mask_count": [0], "freq_mask_max_size": [0], "freq_mask_count": [0],
        "eval_step_interval": 1000,
        "clip_duration_ms": 1500,
        "target_minimization": 0.9, "minimization_metric": None, "maximization_metric": "average_viable_recall",
    }
    (run / "training.yaml").write_text(yaml.dump(config))

    # The same shape of model as the ready-made ones, so it fits Luca the same way.
    subprocess.run([sys.executable, "-m", "microwakeword.model_train_eval", "--training_config", str(run / "training.yaml"),
                    "--train", "1", "--restore_checkpoint", "1", "--test_tf_nonstreaming", "0",
                    "--test_tflite_nonstreaming", "0", "--test_tflite_nonstreaming_quantized", "0",
                    "--test_tflite_streaming", "0", "--test_tflite_streaming_quantized", "1",
                    "--use_weights", "best_weights",
                    "mixednet", "--pointwise_filters", "64,64,64,64", "--repeat_in_block", "1,1,1,1",
                    "--mixconv_kernel_sizes", "[5],[7,11],[9,15],[23]", "--residual_connection", "0,0,0,0",
                    "--first_conv_filters", "32", "--first_conv_kernel_size", "5", "--stride", "3"], check=True)
    made = run / "model" / "tflite_stream_state_internal_quant" / "stream_state_internal_quant.tflite"
    shutil.copy(made, run / "luca.tflite")
    print("saved", run / "luca.tflite")


if __name__ == "__main__":
    main()
