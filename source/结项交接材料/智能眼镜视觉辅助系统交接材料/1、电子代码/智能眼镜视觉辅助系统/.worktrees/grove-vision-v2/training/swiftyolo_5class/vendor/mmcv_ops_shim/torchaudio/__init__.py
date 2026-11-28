"""Import-only torchaudio compatibility shim for image-only Swift-YOLO runs."""


def _unused(*args, **kwargs):
    raise RuntimeError('torchaudio is unavailable because this is an image-only Swift-YOLO training run.')


class _Namespace:
    def __getattr__(self, name):
        return _unused


functional = _Namespace()
transforms = _Namespace()
load = _unused
