"""UTF-8 configuration bridge for ModelAssistant's GB2312-only loader."""

from pathlib import Path

from sscma.utils.config import replace, replace_base_


def write_utf8_config(source: Path, output_dir: Path, options: dict) -> str:
    """Write a ModelAssistant config that mmengine can safely load as UTF-8.

    The upstream helper serializes command-line paths as GB2312, which corrupts
    a Windows workspace path containing Chinese characters before mmengine reads
    it as UTF-8. The architecture base config remains at its original ASCII path.
    """
    source = Path(source).resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    data = source.read_text(encoding="gb2312")
    data = replace(data, options)

    namespace: dict = {}
    exec(data, namespace)
    base = namespace.get("_base_")
    if base:
        if isinstance(base, str):
            base_path = (source.parent / base).resolve().as_posix()
        else:
            base_path = [(source.parent / item).resolve().as_posix() for item in base]
        data = replace_base_(data, base_path)

    destination = output_dir / source.name
    destination.write_text(data, encoding="utf-8")
    return str(destination)
