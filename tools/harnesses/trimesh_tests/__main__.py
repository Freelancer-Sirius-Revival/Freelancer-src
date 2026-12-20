"""CLI entry point for python -m tools.harnesses.trimesh_tests.

python -I (isolated mode) leaves the current folder off the module path, so -m does not find the
package; python -I tools/harnesses/trimesh_tests runs this file as a script, which puts the
repository root on the path itself."""

import sys
from pathlib import Path

if __package__:
    from .runner import main
else:
    sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
    from tools.harnesses.trimesh_tests.runner import main

if __name__ == "__main__":
    sys.exit(main())
