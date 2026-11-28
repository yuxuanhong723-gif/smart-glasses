"""Import-only CBOR shim for unused sensor datasets in an image-only run."""


def _unused(*args, **kwargs):
    raise RuntimeError('CBOR support is unavailable because sensor datasets are not part of Swift-YOLO image training.')


loads = _unused
dumps = _unused
load = _unused
dump = _unused
