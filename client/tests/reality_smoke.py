"""Exercise the Qt engine against the backend's loopback-only REALITY fixture."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid

parser = argparse.ArgumentParser()
parser.add_argument("--backend", type=Path, required=True)
parser.add_argument("--test-binary", type=Path, required=True)
parser.add_argument("--xray", type=Path, required=True)
args = parser.parse_args()
os.environ["ARIGRAM_XRAY_BINARY"] = str(args.xray.resolve())
sys.path.insert(0, str(args.backend.resolve()))
from vpn.xray.tests.test_reality_smoke import RealitySmokeTest

fixture_class = RealitySmokeTest
fixture_class.setUpClass()
try:
    fixture = fixture_class("test_valid_credentials_reach_https_origin")
    path = fixture._subscription_file()
    original = json.loads(path.read_text())
    endpoint = f"https://localhost:{fixture.origin.port}/smoke"
    command = [str(args.test_binary.resolve()), "--probe", str(path),
               str(args.xray.resolve()), endpoint, str(fixture.certificate)]

    def run(label, expected, changed=None, arguments=None):
        path.write_text(json.dumps(changed or original))
        path.chmod(0o600)
        before = fixture.origin.requests
        result = subprocess.run(arguments or command, capture_output=True, timeout=22)
        if result.returncode != expected:
            raise AssertionError(f"{label}: expected {expected}, got {result.returncode}; " + result.stderr.decode(errors="replace"))
        if expected == 0 and fixture.origin.requests != before + 1:
            raise AssertionError("Successful engine must reach the HTTPS origin exactly once")
        print(label + ": PASS", flush=True)

    run("real authenticated SOCKS + REALITY + HTTPS + disconnect cleanup", 0)
    changed = json.loads(json.dumps(original))
    changed["servers"][0]["uri"] = changed["servers"][0]["uri"].replace(fixture.user_id, str(uuid.uuid4()))
    run("wrong UUID never becomes Ready", 2, changed)
    changed = json.loads(json.dumps(original))
    _, other_key = fixture._key_pair()
    changed["servers"][0]["uri"] = changed["servers"][0]["uri"].replace(fixture.reality_public, other_key)
    run("wrong REALITY public key never becomes Ready", 2, changed)
    run("untrusted HTTPS certificate rejected", 2, arguments=command[:-1] + ["system"])
    changed = json.loads(json.dumps(original))
    changed["expires_at"] = int(time.time()) - 1
    run("expired subscription rejected before connection", 4, changed)
    run("unpinned executable rejected", 2, arguments=command[:3] + [sys.executable] + command[4:])
    path.write_text(json.dumps(original))
    parent = subprocess.Popen([command[0], "--hold"] + command[2:], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True)
    try:
        import select
        ready, _, _ = select.select([parent.stdout], [], [], 18)
        if not ready:
            raise AssertionError("Parent-death fixture did not connect")
        child = int(parent.stdout.readline().strip())
        parent.kill()
        parent.wait(timeout=5)
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            stat = Path(f"/proc/{child}/stat")
            if not stat.exists() or stat.read_text().split()[2] == "Z":
                break
            time.sleep(.05)
        else:
            raise AssertionError("Xray survived its controlling process")
        print("controller death terminates Xray on Linux: PASS", flush=True)
    finally:
        if parent.poll() is None:
            parent.kill()
            parent.wait(timeout=5)
finally:
    fixture_class.doClassCleanups()
