#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Exercise the shipping editor's asynchronous reload path using disposable assets.

Usage: test_editor_live.py <sage-lab> <sagelab_live_test> <sdk.zip>
Needs a desktop renderer; ordinary headless CI runs the SDK-level suites instead.
No native input events are synthesized: the editor's existing launch commands
open a deterministic paused session, and this test edits its authoring sources.
"""
import json
import pathlib
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time


def main():
    editor, helper, sdk = map(lambda p: str(pathlib.Path(p).resolve()), sys.argv[1:])
    registry = None
    process = None
    output = []
    with tempfile.TemporaryDirectory(prefix="mochibu-editor-live-") as temporary:
        fixture = pathlib.Path(temporary) / "game"
        provision = subprocess.run([helper, sdk, str(fixture)], check=True, text=True, capture_output=True)
        match = re.search(r'Registry: "([^"]+)"', provision.stdout)
        if not match:
            raise RuntimeError(provision.stdout)
        registry = pathlib.Path(match[1])
        project = json.loads((fixture / "project.sagelab").read_text())
        assets = {a["kind"]: a for a in project["assets"]}
        script = fixture / assets["script"]["source"]
        material = fixture / assets["material"]["source"]
        lines = queue.Queue()
        try:
            process = subprocess.Popen([
                editor, "--registry", str(registry), "--project", str(fixture / "project.sagelab"),
                "--scene", "Main", "--entity", "Crate", "--asset", assets["material"]["name"],
                "--play", "120", "--seek", "60", "--frames", "600",
            ], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

            def read():
                for line in process.stdout:
                    output.append(line.rstrip())
                    lines.put(line)

            reader = threading.Thread(target=read, daemon=True)
            reader.start()

            def expect(text, timeout=25):
                end = time.monotonic() + timeout
                while time.monotonic() < end:
                    try:
                        line = lines.get(timeout=min(1, max(.01, end - time.monotonic())))
                    except queue.Empty:
                        if process.poll() is not None:
                            break
                        continue
                    if text in line:
                        return line
                raise AssertionError(f"Missing {text!r}\n" + "\n".join(output))

            expect("Mochi Club: ready · script generation 1")
            initial = expect("Material reloaded:")
            handle = re.search(r"handle (\d+)", initial).group(1)
            script.write_text("let count = 0; fn main() { while (1) { count = count + 2; yield; } }")
            expect("new replay epoch at tick 60")
            script.write_text("fn main( {")
            expect("Script reload rejected; last good version retained")
            script.write_text("let count = 0; fn main() { while (1) { count = count + 3; yield; } }")
            expect("new replay epoch at tick 60")
            material.write_text("[Preview]\nbase_color = 0.02, 0.8, 0.05, 1\nroughness = 0.5\n")
            reloaded = expect("Material reloaded:")
            assert re.search(r"handle (\d+)", reloaded).group(1) == handle
            assert process.wait(timeout=45) == 0, "\n".join(output)
            reader.join(timeout=2)
            assert any("two SAGE Vulkan viewports" in line for line in output)
            assert not any("PBR preview unavailable" in line or "Sanitizer" in line for line in output)
            print("Shipping editor: startup script, file polling, successful reload, rejected code, recovery, stable material handle, and 600 Vulkan frames passed")
        finally:
            if process and process.poll() is None:
                process.terminate()
                process.wait(timeout=10)
            if registry and registry.name == "registry" and registry.parent.name.startswith("mochibu-live-"):
                shutil.rmtree(registry.parent)


if __name__ == "__main__":
    main()
