"""Compatibility entry point for the installed game-packaging notice collector."""

import importlib.util
from pathlib import Path


spec = importlib.util.spec_from_file_location(
    "cheryl_native_notices", Path(__file__).resolve().parents[2] / "cmake/CherylNativeNotices.py")
collector = importlib.util.module_from_spec(spec)
spec.loader.exec_module(collector)
collect_notices = collector.collect_notices
package_owner = collector.package_owner
main = collector.main


if __name__ == "__main__":
    main()
