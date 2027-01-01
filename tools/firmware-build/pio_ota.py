"""Refresh the generated header on every PlatformIO build, including incremental builds."""
import json
import os
from pathlib import Path
import subprocess
import sys

Import("env")

if not env.IsIntegrationDump():
    build = Path(env.subst("$BUILD_DIR")).resolve()
    generator = Path(env.subst("$PROJECT_DIR")).parent/"tools/firmware-build/ota_config.py"
    # PlatformIO does not watch environment or Git tag changes for CMake.
    desc = build/"project_description.json"
    if desc.is_file():
        version = subprocess.check_output(
            [sys.executable, str(generator.with_name("firmware_version.py"))], text=True
        ).strip()
        if json.loads(desc.read_text(encoding="utf-8"))["project_version"] != version:
            (build/"build.ninja").unlink(missing_ok=True)
    args = [sys.executable,"-B",str(generator),
            "--header",str(build/"ota_config/rd_config.h"),"--mode",str(build/"rd_build_mode.txt")]
    subprocess.run(args,check=True)
    # The component's native CMake path uses the same output directory.
    os.environ["MLX_OTA_PIO_PREPARED"]=build.as_posix()
