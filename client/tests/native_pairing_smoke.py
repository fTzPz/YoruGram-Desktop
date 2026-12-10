"""Exercise the Qt client against a disposable HTTPS pairing protocol fixture."""

import argparse
import base64
from collections import Counter
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import re
import ssl
import subprocess
from tempfile import TemporaryDirectory
from threading import Thread
import time


START = "/v1/vpn/pairings"
EXCHANGE = START + "/exchange"
CANCEL = START + "/cancel"
NATIVE = "/v1/vpn/native/subscription"
TEST_TOKEN = "A" * 43
TEST_PROOF = base64.urlsafe_b64encode(b"p" * 32).decode().rstrip("=")


def manifest():
    return {
        "version": 1,
        "title": "AriVPN test",
        "expires_at": int(time.time()) + 600,
        "servers": [{
            "id": "de-one", "name": "Test node", "country": "DE", "tier": "FREE",
            "host": "vpn.example", "port": 443, "server_name": "cover.example",
            "public_key": base64.urlsafe_b64encode(b"P" * 32).decode().rstrip("="),
            "short_id": "0123456789abcdef", "transport": "vless_reality",
            "uuid": "9a449d0b-2532-42d2-b7c8-d8789ddc5f4d",
            "fingerprint": "chrome", "flow": "xtls-rprx-vision",
        }],
    }


def digest(value):
    return hashlib.sha256(value.encode("ascii")).hexdigest()


class Fixture:
    def __init__(self, scenario, cert, key):
        self.scenario = scenario
        self.counts = Counter()
        self.errors = []
        self.proof_digest = None
        self.bearer_digest = None
        self.pending_at = None
        fixture = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def respond(self, status, body=None, headers=None):
                payload = json.dumps(body or {}).encode()
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(payload)))
                self.send_header("Set-Cookie", "fixture=must-not-be-saved; Path=/; Secure")
                for name, value in (headers or {}).items():
                    self.send_header(name, value)
                self.end_headers()
                try:
                    self.wfile.write(payload)
                except (BrokenPipeError, ConnectionResetError, ssl.SSLEOFError):
                    # Cancellation deliberately closes the original request socket.
                    pass

            def handle_request(self):
                try:
                    return fixture.request(self)
                except AssertionError as error:
                    fixture.errors.append(str(error) or "request shape")
                    self.respond(400)

            do_GET = handle_request
            do_POST = handle_request
            do_DELETE = handle_request

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        self.origin = f"https://127.0.0.1:{self.port}"
        self.foreign = f"https://localhost:{self.port}"
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        self.thread = Thread(target=self.server.serve_forever, daemon=True)

    def request(self, request):
        assert request.headers.get("Host") == f"127.0.0.1:{self.port}", "foreign Host received request"
        assert "Cookie" not in request.headers, "cookie sent to native API"
        method, path = request.command, request.path
        assert path in (START, EXCHANGE, CANCEL, NATIVE), "unexpected URI or secret in URI"
        self.counts[method, path] += 1
        count = self.counts[method, path]

        if method == "POST":
            assert "Authorization" not in request.headers, "bearer sent to pairing API"
            body = json.loads(request.rfile.read(int(request.headers["Content-Length"])))
            if path == START:
                assert set(body) == {"name", "platform", "proof_digest", "token_digest"}
                assert body["name"] == "Windows test profile" and body["platform"] == "windows"
                self.proof_digest, self.bearer_digest = body["proof_digest"], body["token_digest"]
                assert self.proof_digest != self.bearer_digest
                assert all(re.fullmatch(r"[a-f0-9]{64}", key) for key in (self.proof_digest, self.bearer_digest))
                if self.scenario == "redirect":
                    return request.respond(307, headers={"Location": self.foreign + "/stolen"})
                if self.scenario == "throttled":
                    return request.respond(429, headers={"Retry-After": "1"})
                if self.scenario in ("cancel-start", "crash-start"):
                    time.sleep(0.7)
                origin = self.foreign if self.scenario == "spoof" else self.origin
                return request.respond(201, {"code": "C0DE-Q7MZ-2Z6V", "verification_url": origin + "/#vpn-pairing",
                                             "expires_in": 1 if self.scenario == "expired" else 2 if self.scenario == "cancel-expired-exchange" else 30, "interval": 1})
            if path == CANCEL:
                assert set(body) == {"proof"}
                assert digest(body["proof"]) == (self.proof_digest or digest(TEST_PROOF))
                if self.scenario == "cancel-retry" and count == 1:
                    return request.respond(503)
                return request.respond(202, {"state": "canceled"})
            assert path == EXCHANGE and set(body) == {"proof"}
            assert re.fullmatch(r"[A-Za-z0-9_-]{43}", body["proof"])
            assert digest(body["proof"]) == self.proof_digest
            if self.scenario == "cancel-expired-exchange":
                time.sleep(1.2)
                return request.respond(503)
            if self.scenario in ("cancel-exchange", "crash-exchange"):
                time.sleep(0.7)
            if self.scenario in ("recovery", "recover-pending"):
                return request.respond(404)
            if self.scenario == "success" and count == 1:
                self.pending_at = time.monotonic()
                return request.respond(202, headers={"Retry-After": "2"})
            if self.scenario == "success" and count == 2:
                assert time.monotonic() - self.pending_at >= 1.90, "Retry-After not respected"
                return request.respond(409)
            return request.respond(200, {"device_id": "a" * 32, "expires_at": int(time.time()) + 3600,
                                         "state": "pending"})

        assert path == NATIVE
        scheme, _, token = request.headers.get("Authorization", "").partition(" ")
        assert scheme == "Bearer" and re.fullmatch(r"[A-Za-z0-9_-]{43}", token)
        assert digest(token) == (self.bearer_digest or digest(TEST_TOKEN)), "wrong bearer"
        assert request.headers.get("Content-Length") in (None, "0"), "unexpected body"
        if method == "DELETE":
            if self.scenario == "cancel-revoke-retry" and count == 1:
                return request.respond(503)
            if self.scenario in ("cancel-waiting", "cancel-start", "cancel-retry"):
                return request.respond(401)
            if self.scenario == "success" and count == 1:
                return request.respond(503)
            return request.respond(202, {"state": "revocation_pending"})
        assert method == "GET"
        if self.scenario == "credential-redirect":
            if count == 1:
                return request.respond(307, headers={"Location": self.foreign + "/stolen"})
            return request.respond(401)
        if self.scenario == "recover-pending":
            return request.respond(503 if count <= 2 else 401)
        if self.scenario == "success" and count == 1:
            return request.respond(503)
        return request.respond(200, manifest())

    def close(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()


def certificate(root, name):
    cert, key = root / f"{name}.crt", root / f"{name}.key"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", f"/CN={name}", "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost",
                    "-keyout", key, "-out", cert], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--test-binary", required=True, type=Path)
    args = parser.parse_args()
    cases = {
        "success": (1, 3, 2, 2),
        "recovery": (1, 1, 2, 1),
        "recover-pending": (1, 1, 3, 0),
        "redirect": (1, 0, 0, 0),
        "spoof": (1, 0, 0, 0),
        "credential-redirect": (0, 0, 2, 0),
        "restore-revocation": (0, 0, 0, 1),
        "vault-failure": (0, 0, 0, 0),
        "expired": (1, 0, 0, 0),
        "throttled": (1, 0, 0, 0),
        "untrusted": (0, 0, 0, 0),
    }
    cancellation_cases = {
        "cancel-waiting": (1, 0, 0, 1, 1),
        "cancel-start": (1, 0, 0, 1, 1),
        "cancel-exchange": (1, 1, 0, 1, 1),
        "cancel-expired-exchange": (1, 1, 0, 1, 1),
        "cancel-retry": (1, 0, 0, 1, 2),
        "cancel-revoke-retry": (1, 0, 0, 2, 2),
        "restore-cancellation": (0, 0, 0, 1, 1),
        "activate-vault-failure": (1, 1, 0, 1, 1),
        "crash-start": (1, 0, 0, 1, 1),
        "crash-waiting": (1, 0, 0, 1, 1),
        "crash-exchange": (1, 1, 0, 1, 1),
        "remove-failure": (1, 0, 0, 2, 2),
    }
    cases = {key: (*value, 0) for key, value in cases.items()} | cancellation_cases
    with TemporaryDirectory() as directory:
        cert, key = certificate(Path(directory), "fixture")
        untrusted, _ = certificate(Path(directory), "independent")
        for scenario, expected in cases.items():
            fixture = Fixture(scenario, cert, key)
            fixture.thread.start()
            try:
                subprocess.run([args.test_binary, scenario, fixture.origin,
                                untrusted if scenario == "untrusted" else cert], check=True, timeout=20)
                counts = tuple(fixture.counts[k] for k in (("POST", START), ("POST", EXCHANGE), ("GET", NATIVE), ("DELETE", NATIVE), ("POST", CANCEL)))
                if fixture.errors or counts != expected:
                    raise RuntimeError(f"{scenario}: expected counts {expected}, got {counts}; {fixture.errors}")
            finally:
                fixture.close()


if __name__ == "__main__":
    main()
