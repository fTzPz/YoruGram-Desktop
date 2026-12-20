"""Packaging boundary checks; these do not replace native Windows acceptance."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location("nsis_builder", Path(__file__).parents[1] / "build_nsis_installer.py")
builder = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(builder)


class PackagingBoundaryTest(unittest.TestCase):
    def test_pinned_debian_compiler(self):
        digest = "44f04f4049dc8ef479ed4da1479f14214998e0883c8e54e56eedaeec8a1ab732"
        builder.check_compiler_version("v3.13", "0" * 64)
        builder.check_compiler_version("v3.13-1", digest)
        for version, checksum in (("v3.13-1", "0" * 64), ("v3.13-2", digest), ("v3.12", digest)):
            with self.assertRaises(ValueError):
                builder.check_compiler_version(version, checksum)

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "dist"
        self.root.mkdir()

    def write(self, name, contents=b"test fixture"):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(contents)
        return path

    def minimal_dist(self):
        for name in builder.REQUIRED - {"SHA256.json"}:
            self.write(name)
        self.write("verification/Build.json", json.dumps({
            "application": "AriVPN", "version": "0.1.3-alpha", "mode": "TCP SOCKS5",
            "system_tun": False, "commit": "1" * 40,
        }).encode())
        self.refresh_manifest()

    def refresh_manifest(self):
        manifest = builder.inventory(self.root)
        manifest.pop("SHA256.json", None)
        self.write("SHA256.json", json.dumps(manifest).encode())

    def test_allowed_source_names(self):
        for name in ("source/.gitignore", "licenses/Apache-2.0.txt", "client/AriVPN.exe"):
            builder.safe_relative(name)

    def test_nsis_path_injection_and_windows_aliases(self):
        for name in ("../x", "/absolute", "a//b", "x\\y", 'x"y', "x$y", "x\ny", "x:y",
                     "AUX.txt", "x/COM1", "name.", "name ", ".git/config", ".env", ".env.local"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                builder.safe_relative(name)

    def test_symlink_rejected(self):
        target = self.write("outside.txt")
        (self.root / "alias.txt").symlink_to(target)
        with self.assertRaises(ValueError):
            builder.inventory(self.root)

    def test_symlink_directory_rejected(self):
        (self.root / "alias").symlink_to(self.root, target_is_directory=True)
        with self.assertRaises(ValueError):
            builder.inventory(self.root)

    def test_windows_case_collision_rejected(self):
        self.write("Core/Xray.exe")
        self.write("core/xray.exe")
        with self.assertRaises(ValueError):
            builder.inventory(self.root)

    def test_service_and_private_files_rejected(self):
        for name in ("AriVPNService.exe", "core/wintun.dll", "account.key", "data.sqlite", "identity.pfx"):
            path = self.write(name)
            with self.subTest(name=name), self.assertRaises(ValueError):
                builder.inventory(self.root)
            path.unlink()

    def test_complete_manifest_accepted(self):
        self.minimal_dist()
        files, build = builder.validate_dist(self.root)
        self.assertIn("AriVPN.exe", files)
        self.assertIs(build["system_tun"], False)

    def test_tampered_payload_rejected(self):
        self.minimal_dist()
        self.write("AriVPN.exe", b"tampered")
        with self.assertRaises(ValueError):
            builder.validate_dist(self.root)

    def test_unlisted_payload_rejected(self):
        self.minimal_dist()
        self.write("unexpected.dll")
        with self.assertRaises(ValueError):
            builder.validate_dist(self.root)

    def test_experimental_metadata_rejected(self):
        self.minimal_dist()
        data = builder.unique_json(self.root / "verification/Build.json")
        data["system_tun"] = True
        self.write("verification/Build.json", json.dumps(data).encode())
        self.refresh_manifest()
        with self.assertRaises(ValueError):
            builder.validate_dist(self.root)

    def test_ambiguous_json_rejected(self):
        path = self.write("ambiguous.json", b'{"system_tun":false,"system_tun":true}')
        with self.assertRaises(ValueError):
            builder.unique_json(path)

    def test_nsis_literal_escaping(self):
        self.assertEqual(builder.nsis_string('$name"'), '$$name$\\"')
        with self.assertRaises(ValueError):
            builder.nsis_string("line\nbreak")


if __name__ == "__main__":
    unittest.main()
