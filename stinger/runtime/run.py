#!/usr/bin/env python3
"""Start the Stinger runtime from wherever this folder is installed: python3 -I run.py [--port 47950] (or run.py bridge ...)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
if sys.argv[1:2] == ['bridge']:
    from stinger_runtime.bridge import main
    sys.exit(main(sys.argv[2:]))
from stinger_runtime.__main__ import main  # noqa: E402

sys.exit(main())
