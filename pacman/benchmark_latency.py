#!/usr/bin/env python3
"""
Computational Latency Benchmark for the PACMAN PPO Agent.
Measures inference time on CPU to verify O-RAN Near-RT RIC timing compliance (10 ms - 1000 ms).
"""

import argparse
from pathlib import Path
import sys
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from stable_baselines3 import PPO

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from pacman.train_ppo import ORanConflictEnv


class LatencyBenchmark:
    """CPU inference latency benchmark for the PPO agent."""

    def __init__(self, data_path: Path, num_iterations: int = 10000, model_path: Path | None = None):
        self.data_path = Path(data_path)
        self.num_iterations = num_iterations
        self.model_path = Path(model_path) if model_path else None
        self.observation_times: list[float] = []
        self.action_times: list[float] = []
        self.total_times: list[float] = []
        self.stats: dict = {}
        self.compliance: dict = {}

    def setup_environment(self) -> None:
        self.env = ORanConflictEnv(self.data_path, mode="test")
        self.env.reset(seed=1)

        if self.model_path is not None:
            print(f"[MODEL] Loading pretrained PPO checkpoint: {self.model_path}")
            self.model = PPO.load(self.model_path, device="cpu")
        else:
            print("[MODEL] Creating fresh CPU MlpPolicy PPO model...")
            self.model = PPO(
                "MlpPolicy",
                self.env,
                learning_rate=3e-4,
                n_steps=2048,
                batch_size=64,
                n_epochs=10,
                gamma=0.99,
                gae_lambda=0.95,
                clip_range=0.2,
                ent_coef=0.01,
                device="cpu",
                verbose=0,
            )

        self.obs_dim = int(self.model.observation_space.shape[0])
        print(f"[MODEL] Observation space shape: ({self.obs_dim},)")

    def _adapt_obs(self, obs: np.ndarray) -> np.ndarray:
        """Match observation dimensionality for 3-dim exported or 5-dim full PPO models."""
        if obs.shape[0] == self.obs_dim:
            return obs
        if self.obs_dim == 3 and obs.shape[0] >= 5:
            # 3-feature contract: [Load, PP, Conflict_Severity]
            return np.array([obs[0], obs[1], obs[4]], dtype=np.float32)
        return obs[: self.obs_dim].astype(np.float32)

    def run_benchmark(self) -> None:
        print(f"[BENCH] Running {self.num_iterations:,} inference iterations...")
        obs, _ = self.env.reset(seed=1)

        # Warmup pass so PyTorch JIT/caches stabilize
        model_obs = self._adapt_obs(obs)
        for _ in range(20):
            self.model.predict(model_obs, deterministic=True)

        step_every = max(1, self.num_iterations // 10)
        for i in range(self.num_iterations):
            t0 = time.perf_counter()

            t_obs0 = time.perf_counter()
            raw_obs = self.env._get_obs()
            model_obs = self._adapt_obs(raw_obs)
            t_obs1 = time.perf_counter()

            t_act0 = time.perf_counter()
            action, _ = self.model.predict(model_obs, deterministic=True)
            t_act1 = time.perf_counter()

            t1 = time.perf_counter()

            self.observation_times.append((t_obs1 - t_obs0) * 1000.0)
            self.action_times.append((t_act1 - t_act0) * 1000.0)
            self.total_times.append((t1 - t0) * 1000.0)

            obs, _, done, _, _ = self.env.step(action)
            if done:
                obs, _ = self.env.reset(seed=1)

            if (i + 1) % step_every == 0:
                pct = (i + 1) / self.num_iterations * 100.0
                print(f"  Progress: {pct:5.1f}% | Mean total latency: {np.mean(self.total_times):.3f} ms")

    def calculate_statistics(self) -> None:
        def summarize(values: list[float]) -> dict[str, float]:
            arr = np.asarray(values, dtype=float)
            return {
                "mean": float(np.mean(arr)),
                "std": float(np.std(arr)),
                "min": float(np.min(arr)),
                "max": float(np.max(arr)),
                "median": float(np.median(arr)),
                "p95": float(np.percentile(arr, 95)),
                "p99": float(np.percentile(arr, 99)),
            }

        self.stats = {
            "observation": summarize(self.observation_times),
            "action": summarize(self.action_times),
            "total": summarize(self.total_times),
        }
        totals = np.asarray(self.total_times, dtype=float)
        self.compliance = {
            "within_10ms": float(np.mean(totals <= 10.0) * 100.0),
            "within_100ms": float(np.mean(totals <= 100.0) * 100.0),
            "within_1000ms": float(np.mean(totals <= 1000.0) * 100.0),
            "above_1000ms": float(np.mean(totals > 1000.0) * 100.0),
        }

    def print_results(self) -> None:
        print("\n" + "=" * 70)
        print("PPO INFERENCE LATENCY BENCHMARK RESULTS (CPU)")
        print("=" * 70)
        for name, label in [("observation", "Observation"), ("action", "PPO Prediction"), ("total", "Total")]:
            s = self.stats[name]
            print(f"{label:15s} | mean={s['mean']:.3f} +/- {s['std']:.3f} ms | p95={s['p95']:.3f} ms | p99={s['p99']:.3f} ms")
        print(f"O-RAN Near-RT RIC (<= 1000 ms): {self.compliance['within_1000ms']:.2f}% | <= 10 ms: {self.compliance['within_10ms']:.2f}%")
        print("=" * 70)

    def save_outputs(self, output_dir: Path) -> None:
        output_dir = Path(output_dir)
        output_dir.mkdir(parents=True, exist_ok=True)

        df = pd.DataFrame({
            "iteration": range(1, len(self.total_times) + 1),
            "observation_time_ms": self.observation_times,
            "prediction_time_ms": self.action_times,
            "total_time_ms": self.total_times,
        })
        df.to_csv(output_dir / "latency_benchmark_raw_data.csv", index=False)

        report = (
            "PACMAN PPO INFERENCE LATENCY BENCHMARK\n"
            f"Data: {self.data_path}\n"
            f"Model: {self.model_path or 'fresh CPU MlpPolicy'}\n"
            f"Iterations: {self.num_iterations}\n"
            f"Total mean (ms): {self.stats['total']['mean']:.4f}\n"
            f"Total std (ms):  {self.stats['total']['std']:.4f}\n"
            f"Total P95 (ms):  {self.stats['total']['p95']:.4f}\n"
            f"Total P99 (ms):  {self.stats['total']['p99']:.4f}\n"
            f"Within 10 ms:    {self.compliance['within_10ms']:.2f}%\n"
            f"Within 1000 ms:  {self.compliance['within_1000ms']:.2f}%\n"
        )
        (output_dir / "latency_benchmark_report.txt").write_text(report, encoding="utf-8")

        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12, 4.8))
        sorted_data = np.sort(self.total_times)
        cdf = np.arange(1, len(sorted_data) + 1) / len(sorted_data)
        ax1.plot(sorted_data, cdf, linewidth=2.0, color="#27ae60", label="Total Latency")
        ax1.axvline(x=self.stats["total"]["p99"], color="#2980b9", linestyle=":", linewidth=1.8,
                    label=f"P99 ({self.stats['total']['p99']:.2f} ms)")
        ax1.set_xlabel("Latency (ms)")
        ax1.set_ylabel("CDF")
        ax1.set_title("PPO Inference Latency CDF")
        ax1.grid(True, alpha=0.3)
        ax1.legend()

        ax2.hist(self.total_times, bins=40, alpha=0.8, color="#3498db", edgecolor="black")
        ax2.axvline(x=self.stats["total"]["mean"], color="#c0392b", linestyle="-", linewidth=2.0,
                    label=f"Mean ({self.stats['total']['mean']:.2f} ms)")
        ax2.axvline(x=self.stats["total"]["p99"], color="#f39c12", linestyle="--", linewidth=2.0,
                    label=f"P99 ({self.stats['total']['p99']:.2f} ms)")
        ax2.set_xlabel("Latency (ms)")
        ax2.set_ylabel("Count")
        ax2.set_title("PPO Inference Latency Distribution")
        ax2.grid(True, alpha=0.3, axis="y")
        ax2.legend()

        fig.tight_layout()
        fig.savefig(output_dir / "Fig_Latency_CDF_Benchmark.pdf", dpi=300, bbox_inches="tight")
        fig.savefig(output_dir / "Fig_Latency_CDF_Benchmark.png", dpi=300, bbox_inches="tight")
        plt.close(fig)
        print(f"Saved latency outputs to {output_dir}")


def main() -> None:
    default_data = REPO_ROOT / "outputs" / "results_scenarios" / "results_scenario_ppo_seed1.csv"
    default_model = REPO_ROOT / "models" / "results_PPO_learned_Combined.zip"
    default_output = REPO_ROOT / "outputs" / "latency_benchmark"

    parser = argparse.ArgumentParser(description="Benchmark PPO inference latency on CPU.")
    parser.add_argument("--data", type=Path, default=default_data, help="Path to input CSV")
    parser.add_argument(
        "--model",
        type=Path,
        default=default_model if default_model.exists() else None,
        help="Optional path to pretrained PPO .zip checkpoint",
    )
    parser.add_argument("--iterations", type=int, default=2000, help="Number of inference steps")
    parser.add_argument("--output", type=Path, default=default_output, help="Output directory")
    args = parser.parse_args()

    benchmark = LatencyBenchmark(args.data, num_iterations=args.iterations, model_path=args.model)
    benchmark.setup_environment()
    benchmark.run_benchmark()
    benchmark.calculate_statistics()
    benchmark.print_results()
    benchmark.save_outputs(args.output)


if __name__ == "__main__":
    main()
