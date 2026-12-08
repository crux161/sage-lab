# SPDX-License-Identifier: MPL-2.0
"""Exercise the shipped import path with valid and hostile SDK ZIPs."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import zipfile

EXECUTABLE = sys.argv.pop(1)
HOST = sys.argv.pop(1)


class SdkValidation(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="sagelab-tests-")
        self.root = Path(self.temp.name)
        self.registry = self.root / "registry"
        self.files = {"LICENSE": b"test license", "lib/engine": b"engine fixture",
                      "lib/pack": b"pack fixture", "bin/sage_pack": b"cli fixture"}
        self.manifest = {
            "schema_version": 1, "engine": "sage", "version": "0.14.0", "abi_version": 1,
            "target_triple": HOST, "license": "Apache-2.0",
            "runtime": {"engine_dylib": "lib/engine", "pack_dylib": "lib/pack", "pack_cli": "bin/sage_pack"},
            "capabilities": dict.fromkeys(["vulkan", "vk_interop", "multi_viewport", "authoring_budget"], True),
            "formats": {"SAGEPAK2": 2, "SAGETEX1": 1, "SAGEAUD1": 1, "SAGEBIN1": 1,
                        "SAGEMSH2": 2, "SAGEMTL1": 1, "SAGESDF1": 1, "SAGEANM1": 1,
                        "SAGESCN1": 1, "SAGEPHY1": 1},
            "files": [{"path": path, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
                      for path, data in self.files.items()]}

    def tearDown(self):
        self.temp.cleanup()

    def pack(self, extra=None):
        path = self.root / "sdk.zip"
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            for name, data in self.files.items():
                archive.writestr("./" + name, data)
            archive.writestr("sage-sdk.json", json.dumps(self.manifest))
            if extra:
                extra(archive)
        return path

    def run_pack(self, succeeds, contains="", extra=None):
        result = subprocess.run([EXECUTABLE, "--registry", str(self.registry), "--validate-sdk", str(self.pack(extra))],
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode == 0, succeeds, result.stdout + result.stderr)
        self.assertIn(contains, result.stdout + result.stderr)
        self.assertFalse(list(self.registry.glob(".import-*")), "Failed import left staging files")
        return result

    def test_import_is_persistent_and_idempotent(self):
        self.run_pack(True, "SHA-256 verified")
        first = json.loads((self.registry / "settings.json").read_text())["engine"]
        self.run_pack(True)
        self.assertEqual(len(list((self.registry / "engines").iterdir())), 1)
        self.manifest["version"] = "0.15.0"
        self.run_pack(True)
        self.assertEqual(len(list((self.registry / "engines").iterdir())), 2)
        self.assertNotEqual(first, json.loads((self.registry / "settings.json").read_text())["engine"])

    def test_bad_abi(self):
        self.manifest["abi_version"] = 2
        self.run_pack(False, "Unsupported SAGE ABI")

    def test_bad_schema(self):
        self.manifest["schema_version"] = 2
        self.run_pack(False, "manifest schema")

    def test_unknown_engine(self):
        self.manifest["engine"] = "other"
        self.run_pack(False, "Unsupported engine adapter")

    def test_wrong_architecture(self):
        self.manifest["target_triple"] = "unsupported-host"
        self.run_pack(False, "cannot run on")

    def test_format_mismatch(self):
        self.manifest["formats"]["SAGEBIN1"] = 99
        self.run_pack(False, "Unsupported format version: SAGEBIN1")

    def test_missing_field(self):
        del self.manifest["formats"]["SAGEBIN1"]
        self.run_pack(False, "Missing manifest field")

    def test_wrong_json_type(self):
        self.manifest["abi_version"] = "1"
        self.run_pack(False, "JSON value type")

    def test_capability_missing(self):
        self.manifest["capabilities"]["vk_interop"] = False
        self.run_pack(False, "lacks E0 capability")

    def test_tampered_file(self):
        self.files["lib/engine"] = b"ENGINE fixture"
        self.run_pack(False, "SHA-256 mismatch")

    def test_wrong_size(self):
        self.manifest["files"][0]["bytes"] += 1
        self.run_pack(False, "Size mismatch")

    def test_unlisted_payload(self):
        self.run_pack(False, "Unlisted SDK file", lambda a: a.writestr("lib/extra", b"unexpected"))

    def test_missing_payload(self):
        del self.files["lib/engine"]
        self.run_pack(False, "Missing SDK file")

    def test_runtime_path_must_be_hashed(self):
        self.manifest["runtime"]["engine_dylib"] = "lib/not-listed"
        self.run_pack(False, "Runtime file is not hashed")

    def test_manifest_traversal(self):
        self.manifest["files"][0]["path"] = "../escape"
        self.run_pack(False, "Path traversal")

    def test_zip_traversal(self):
        self.run_pack(False, "Path traversal", lambda a: a.writestr("../escape", b"bad"))
        self.assertFalse((self.root / "escape").exists())

    def test_zip_absolute_path(self):
        self.run_pack(False, "Absolute SDK path", lambda a: a.writestr("/absolute", b"bad"))

    def test_zip_windows_path(self):
        self.run_pack(False, "Unsafe SDK path", lambda a: a.writestr("C:\\escape", b"bad"))

    def test_case_colliding_zip_entries(self):
        self.run_pack(False, "Duplicate ZIP entry", lambda a: a.writestr("LIB/ENGINE", b"bad"))

    def test_symlink_entry(self):
        def link(archive):
            info = zipfile.ZipInfo("link")
            info.create_system = 3
            info.external_attr = (0o120777 << 16)
            archive.writestr(info, "../../escape")
        self.run_pack(False, "Links are not allowed", link)

    def test_tampered_install_cannot_be_reused(self):
        self.run_pack(True)
        engine = next((self.registry / "engines").iterdir()) / "lib/engine"
        engine.write_bytes(b"ENGINE fixture")
        self.run_pack(False, "SHA-256 mismatch")

    def test_invalid_json(self):
        path = self.root / "broken.zip"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("sage-sdk.json", '{"schema_version":1')
        result = subprocess.run([EXECUTABLE, "--registry", str(self.registry), "--validate-sdk", str(path)], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Invalid JSON", result.stderr)

    def test_host_toolchain_registration(self):
        tools = self.root / "compiler pack"
        tools.mkdir()
        for name in ["cc", "c++"]:
            (tools / name).write_text("compiler fixture")
            (tools / name).chmod(0o755)
        (tools / "sagelab-toolchain.json").write_text(json.dumps({
            "schema_version": 1, "name": "Fixture host", "version": "1.0", "target": HOST,
            "c_compiler": "cc", "cxx_compiler": "c++"}))
        result = subprocess.run([EXECUTABLE, "--registry", str(self.registry), "--import-toolchain", str(tools)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        saved = json.loads(next((self.registry / "toolchains").glob("*.json")).read_text())
        self.assertEqual(Path(saved["c_compiler"]), (tools / "cc").resolve())

    def toolchain_fixture(self, kind):
        tools = self.root / "toolchain"
        (tools / "bin").mkdir(parents=True)
        if kind == "nimbus":
            (tools / "share/cmake").mkdir(parents=True)
            names = ["bin/nimbus-cc", "bin/nimbus-c++", "share/cmake/nimbus.toolchain.cmake"]
            for name in names:
                (tools / name).write_text("tool fixture")
                (tools / name).chmod(0o755)
            (tools / "versions.json").write_text(json.dumps({"target": "aarch64-unknown-kumo"}))
            names.append("versions.json")
            files = {name: {"size": (tools / name).stat().st_size,
                            "sha256": hashlib.sha256((tools / name).read_bytes()).hexdigest()} for name in names}
            (tools / "bin/kumo-cc").symlink_to("nimbus-cc")
            files["bin/kumo-cc"] = {"symlink": "nimbus-cc"}
            (tools / "NIMBUS-SDK.json").write_text(json.dumps({
                "schema": 1, "name": "NIMBUS fixture", "version": "0.1.0+abi5",
                "target": "aarch64-unknown-kumo", "files": files}))
        else:
            (tools / "bin/kumo-cc").write_text("tool fixture")
            (tools / "bin/kumo-cc").chmod(0o755)
            (tools / "artifact").write_bytes(b"sdk artifact")
            (tools / "versions.json").write_text(json.dumps({
                "schema": 1, "layout": "kumo-sdk/1", "assembled": "2026-12-07", "target": "aarch64-unknown-kumo",
                "artifacts": {"artifact": hashlib.sha256(b"sdk artifact").hexdigest()}}))
        return tools

    def import_toolchain(self, tools, succeeds, message=""):
        result = subprocess.run([EXECUTABLE, "--registry", str(self.registry), "--import-toolchain", str(tools)], capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, succeeds, result.stdout + result.stderr)
        self.assertIn(message, result.stdout + result.stderr)

    def test_nimbus_hashes_and_declared_aliases(self):
        self.import_toolchain(self.toolchain_fixture("nimbus"), True, "Registered NIMBUS fixture")

    def test_nimbus_tampering(self):
        tools = self.toolchain_fixture("nimbus")
        (tools / "bin/nimbus-cc").write_text("TOOL fixture")
        self.import_toolchain(tools, False, "SHA-256 mismatch")

    def test_nimbus_alias_escape(self):
        tools = self.toolchain_fixture("nimbus")
        (tools / "bin/kumo-cc").unlink()
        (tools / "bin/kumo-cc").symlink_to("../../../escape")
        self.import_toolchain(tools, False, "symlink mismatch")

    def test_kumo_c_only_profile(self):
        self.import_toolchain(self.toolchain_fixture("kumo"), True, "Registered KUMO SDK")
        saved = json.loads(next((self.registry / "toolchains").glob("*.json")).read_text())
        self.assertEqual(saved["cxx_compiler"], "")
        self.assertIn("artifact hashes", saved["integrity"])

    def test_kumo_artifact_tampering(self):
        tools = self.toolchain_fixture("kumo")
        (tools / "artifact").write_bytes(b"tampered artifact")
        self.import_toolchain(tools, False, "KUMO artifact SHA-256 mismatch")

    def test_missing_toolchain_compiler(self):
        tools = self.toolchain_fixture("kumo")
        (tools / "bin/kumo-cc").unlink()
        self.import_toolchain(tools, False, "Compiler does not exist")


if __name__ == "__main__":
    unittest.main()
