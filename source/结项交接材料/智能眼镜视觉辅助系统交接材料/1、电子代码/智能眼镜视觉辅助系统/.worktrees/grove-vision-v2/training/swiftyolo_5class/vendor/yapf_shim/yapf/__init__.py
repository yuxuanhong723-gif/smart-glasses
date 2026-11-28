"""Minimal YAPF compatibility shim for MMEngine configuration rendering.

The training runner only needs ``__version__`` and ``FormatCode`` to render
configuration text for logs.  This avoids the Windows grammar-cache stall in
the installed YAPF package; it is not used to transform model code.
"""

__version__ = "0.40.2"
