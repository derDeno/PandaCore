"""Refresh changed assets on incremental PlatformIO builds that skip CMake."""

import json
from pathlib import Path
import runpy

Import("env")

build = Path(env.subst("$BUILD_DIR"))
config = json.loads((build / "config/sdkconfig.json").read_text(encoding="utf-8"))
if config.get("PANDACORE_WEB_ASSETS"):
    pack = runpy.run_path(env.File("pack_web.py").get_abspath())["pack"]
    pack(Path(env.subst("$PROJECT_DIR")) / "web", build / "pandacore/assets.inc")
