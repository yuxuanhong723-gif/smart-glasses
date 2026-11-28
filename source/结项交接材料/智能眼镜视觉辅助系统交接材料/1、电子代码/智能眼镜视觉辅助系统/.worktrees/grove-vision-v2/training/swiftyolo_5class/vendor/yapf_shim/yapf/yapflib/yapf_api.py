"""Configuration-rendering subset of the YAPF public API."""


def FormatCode(unformatted_source: str, style_config=None, verify: bool = False):
    """Return source unchanged; MMEngine uses this only for pretty logging."""
    return unformatted_source, False
