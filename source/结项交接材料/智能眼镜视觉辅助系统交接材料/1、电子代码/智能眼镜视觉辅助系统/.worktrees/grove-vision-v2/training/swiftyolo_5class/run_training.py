"""Start ModelAssistant training while preserving UTF-8 Windows paths."""

from pathlib import Path

from training.swiftyolo_5class.utf8_config import write_utf8_config


def enable_trusted_checkpoint_loading() -> None:
    """Restore PyTorch's pre-2.6 behavior for our locally generated checkpoints."""
    import torch

    if getattr(torch.load, "_swiftyolo_trusted", False):
        return
    original_load = torch.load

    def load_with_training_state(*args, **kwargs):
        kwargs.setdefault("weights_only", False)
        return original_load(*args, **kwargs)

    load_with_training_state._swiftyolo_trusted = True
    torch.load = load_with_training_state


def configure_runtime(config, data_root: Path) -> None:
    """Keep logs and COCO evaluation independent of Chinese Windows paths."""
    data_root = Path(data_root)
    config.visualizer.vis_backends = [dict(type="LocalVisBackend")]
    config.train_cfg.max_epochs = config.epochs
    config.train_cfg.val_interval = config.val_interval
    config.default_hooks.param_scheduler.max_epochs = config.epochs

    if "val_evaluator" in config:
        config.val_evaluator.ann_file = str(data_root / config.val_ann)
    if "test_evaluator" in config:
        test_ann = config.get("test_ann", config.val_ann)
        config.test_evaluator.ann_file = str(data_root / test_ann)


def main() -> None:
    enable_trusted_checkpoint_loading()
    import sscma.utils
    from sscma.tools import train

    def utf8_load_config(filename: str, folder: str, cfg_options: dict | None = None) -> str:
        return write_utf8_config(Path(filename), Path(folder), cfg_options or {})

    original_build_config = train.build_config

    def build_config_without_tensorboard(args):
        args, config = original_build_config(args)
        configure_runtime(config, Path(config.data_root))
        return args, config

    # train.build_config imports this attribute immediately before loading the
    # temporary config, so the upstream package itself remains untouched.
    sscma.utils.load_config = utf8_load_config
    train.build_config = build_config_without_tensorboard
    train.main()


if __name__ == "__main__":
    main()
