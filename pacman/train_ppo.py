import argparse
import importlib.util
from pathlib import Path
import os

import gymnasium as gym
from gymnasium import spaces
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from stable_baselines3 import PPO
from stable_baselines3.common.callbacks import BaseCallback

REPO_ROOT = Path(__file__).resolve().parents[1]

# --- Configuration ---
TRAIN_SPLIT = 0.70
VAL_SPLIT = 0.20
TEST_SPLIT = 0.10


class ValidationCallback(BaseCallback):
    """Callback for validation during training."""

    def __init__(self, val_env, eval_freq=1000):
        super().__init__()
        self.val_env = val_env
        self.eval_freq = eval_freq
        self.val_rewards = []

    def _on_step(self) -> bool:
        if self.n_calls % self.eval_freq == 0:
            obs, _ = self.val_env.reset()
            val_reward = 0.0
            done = False
            while not done:
                action, _ = self.model.predict(obs, deterministic=True)
                obs, reward, done, truncated, _ = self.val_env.step(action)
                val_reward += reward
            self.val_rewards.append(val_reward)
            self.logger.record("val/mean_reward", val_reward)
        return True


class ORanConflictEnv(gym.Env):
    """
    O-RAN Conflict Mitigation Environment with temporal 70-20-10 split.

    Data split:
    - 70% Train: Used for PPO policy learning
    - 20% Validation: Used for hyperparameter tuning and early stopping
    - 10% Test: Used only for final evaluation (unseen data)
    """

    def __init__(self, data_path, mode="train", total_steps=None):
        super().__init__()

        print(f"[DATA] Loading data: {data_path}")
        df_test = pd.read_csv(data_path, nrows=5)
        has_header = df_test.columns[0] != "0"

        if has_header:
            self.data = pd.read_csv(data_path)
        else:
            col_names = [
                "Time_s", "Load", "PP", "HFR", "Packet_Loss",
                "SINR_dB", "RSRP_dBm", "PRB_Util", "CB",
                "Throughput_kbps", "Satisfaction", "Spectral_Efficiency",
                "Conflict_Severity", "MRO_TTT", "MRO_Hyst", "MLB_CIO",
                "Mode", "Seed",
            ]
            self.data = pd.read_csv(data_path, names=col_names, header=None)
            if isinstance(self.data.iloc[0]["Load"], str):
                self.data = pd.read_csv(data_path, names=col_names, header=0)

        if "Seed" in self.data.columns and self.data["Seed"].nunique() > 1:
            print(f"[DATA] Aggregating {self.data['Seed'].nunique()} seeds...")
            self.data = self.data.groupby("Time_s").agg({
                "Load": "mean",
                "PP": "mean",
                "HFR": "mean",
                "Packet_Loss": "mean",
                "SINR_dB": "mean",
                "RSRP_dBm": "mean",
                "PRB_Util": "mean",
                "CB": "mean",
                "Throughput_kbps": "mean",
                "Satisfaction": "mean",
                "Spectral_Efficiency": "mean",
                "Conflict_Severity": "mean",
                "MRO_TTT": "first",
                "MRO_Hyst": "first",
                "MLB_CIO": "first",
                "Mode": "first",
            }).reset_index()

        total_len = len(self.data)
        if total_steps:
            total_len = min(total_len, total_steps)

        train_end = int(total_len * TRAIN_SPLIT)
        val_end = int(total_len * (TRAIN_SPLIT + VAL_SPLIT))

        if mode == "train":
            self.data = self.data.iloc[:train_end].copy()
            print(f"[SPLIT] Train set: {len(self.data)} steps (70%)")
        elif mode == "val":
            self.data = self.data.iloc[train_end:val_end].copy()
            print(f"[SPLIT] Validation set: {len(self.data)} steps (20%)")
        elif mode == "test":
            self.data = self.data.iloc[val_end:total_len].copy()
            print(f"[SPLIT] Test set: {len(self.data)} steps (10%)")
        else:
            raise ValueError(f"Invalid mode: {mode}")

        self.mode = mode
        self.current_step = 0
        self.episode_reward = 0.0

        # Action space: continuous adjustment of handover threshold
        self.action_space = spaces.Box(low=-1.0, high=1.0, shape=(1,), dtype=np.float32)

        # Observation space: [Load, PP, HFR, Packet_Loss, Conflict_Severity]
        self.observation_space = spaces.Box(low=0, high=1, shape=(5,), dtype=np.float32)

        self.ho_threshold = 3.0

    def reset(self, *, seed: int = None, options: dict = None):
        super().reset(seed=seed, options=options)
        self.current_step = 0
        self.episode_reward = 0.0
        self.ho_threshold = 3.0
        return self._get_obs(), {}

    def _get_obs(self):
        if self.current_step >= len(self.data):
            self.current_step = len(self.data) - 1

        row = self.data.iloc[self.current_step]
        load = float(row["Load"])
        pp = float(row["PP"])
        hfr = float(row["HFR"]) * 10
        packet_loss = float(row["Packet_Loss"]) * 5
        conflict = float(row["Conflict_Severity"])

        return np.array([
            np.clip(load, 0, 1),
            np.clip(pp, 0, 1),
            np.clip(hfr, 0, 1),
            np.clip(packet_loss, 0, 1),
            np.clip(conflict, 0, 1),
        ], dtype=np.float32)

    def step(self, action):
        row = self.data.iloc[self.current_step]

        adjustment = float(action[0]) * 0.5
        self.ho_threshold = np.clip(self.ho_threshold + adjustment, 0.5, 6.0)

        load = float(row["Load"])
        pp = float(row["PP"])
        hfr = float(row["HFR"])
        packet_loss = float(row["Packet_Loss"])
        conflict = float(row["Conflict_Severity"])
        throughput = float(row["Throughput_kbps"])

        load_penalty = -abs(load - 0.75) * 5.0
        pp_penalty = -pp * 15.0
        hfr_penalty = -hfr * 50.0
        pl_penalty = -packet_loss * 20.0
        conflict_bonus = -conflict * 10.0
        tp_reward = (throughput - 5000) / 5000.0

        reward = (
            load_penalty + pp_penalty + hfr_penalty
            + pl_penalty + conflict_bonus + tp_reward
        )

        self.episode_reward += reward
        self.current_step += 1

        done = self.current_step >= len(self.data) - 1
        truncated = False

        obs = self._get_obs()
        info = {
            "episode_reward": self.episode_reward,
            "ho_threshold": self.ho_threshold,
            "load": load,
            "pp": pp,
        }
        return obs, reward, done, truncated, info


def train_ppo_with_split(data_path, output_dir=None):
    """Train PPO with temporal 70-20-10 split."""
    if output_dir is None:
        output_dir = str(REPO_ROOT / "outputs" / "ppo_training")

    print("\n" + "=" * 70)
    print("PPO TRAINING WITH 70-20-10 SPLIT")
    print("=" * 70)

    os.makedirs(output_dir, exist_ok=True)

    env_train = ORanConflictEnv(data_path, mode="train")
    env_val = ORanConflictEnv(data_path, mode="val")
    env_test = ORanConflictEnv(data_path, mode="test")

    val_callback = ValidationCallback(env_val, eval_freq=500)

    model = PPO(
        "MlpPolicy",
        env_train,
        verbose=1,
        learning_rate=3e-4,
        n_steps=2048,
        batch_size=64,
        n_epochs=10,
        gamma=0.99,
        gae_lambda=0.95,
        clip_range=0.2,
        ent_coef=0.01,
        tensorboard_log=(
            f"{output_dir}/tensorboard/" if importlib.util.find_spec("tensorboard") else None
        ),
        device="cpu",
        seed=1,
    )

    total_timesteps = len(env_train.data) * 10
    print(f"\nTraining for {total_timesteps} timesteps...")
    model.learn(total_timesteps=total_timesteps, callback=val_callback)

    model_path = f"{output_dir}/ppo_model_70_20_10"
    model.save(model_path)
    print(f"\nModel saved to {model_path}.zip")

    obs, _ = env_test.reset()
    test_metrics = {
        "load": [], "pp": [], "hfr": [], "packet_loss": [],
        "throughput": [], "satisfaction": [],
    }
    done = False
    episode_reward = 0.0
    while not done:
        action, _ = model.predict(obs, deterministic=True)
        obs, reward, done, truncated, _ = env_test.step(action)
        episode_reward += reward

        row = env_test.data.iloc[env_test.current_step - 1]
        test_metrics["load"].append(float(row["Load"]))
        test_metrics["pp"].append(float(row["PP"]))
        test_metrics["hfr"].append(float(row["HFR"]))
        test_metrics["packet_loss"].append(float(row["Packet_Loss"]))
        test_metrics["throughput"].append(float(row["Throughput_kbps"]))
        test_metrics["satisfaction"].append(float(row["Satisfaction"]))

    print(f"\nTest Total Reward: {episode_reward:.2f}")
    for metric, values in test_metrics.items():
        if values:
            print(f"  {metric}: {np.mean(values):.4f} +/- {np.std(values):.4f}")

    results_df = pd.DataFrame(test_metrics)
    results_path = f"{output_dir}/test_results_70_20_10.csv"
    results_df.to_csv(results_path, index=False)

    if val_callback.val_rewards:
        plt.figure(figsize=(10, 6))
        plt.plot(val_callback.val_rewards, label="Validation Reward")
        plt.xlabel("Evaluation Step")
        plt.ylabel("Reward")
        plt.title("Validation Reward During Training")
        plt.legend()
        plt.grid(True, alpha=0.3)
        plt.savefig(f"{output_dir}/validation_curve.png", dpi=300, bbox_inches="tight")
        plt.close()

    return model, test_metrics


def main():
    default_input = REPO_ROOT / "outputs" / "results_scenarios" / "results_scenario_ppo_seed1.csv"
    default_output = REPO_ROOT / "outputs" / "ppo_training"

    parser = argparse.ArgumentParser(
        description="PPO Training with 70-20-10 Split for O-RAN",
    )
    parser.add_argument(
        "--input",
        type=str,
        default=str(default_input),
        help="Input CSV file with scenario data",
    )
    parser.add_argument(
        "--output",
        type=str,
        default=str(default_output),
        help="Output directory for models and results",
    )
    args = parser.parse_args()
    train_ppo_with_split(args.input, args.output)
    print("\nTraining completed successfully.")


if __name__ == "__main__":
    main()
