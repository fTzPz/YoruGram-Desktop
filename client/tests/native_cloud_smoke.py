"""Exercise the actual Qt Cloud controller over disposable local TLS. No device claim."""

import argparse
from collections import Counter
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import re
import socket
import ssl
import subprocess
from tempfile import TemporaryDirectory
from threading import Thread
import time

PREFIX = "/v1/cloud/native/"


def document(revision=0, enabled=False, theme="dark"):
    return {"schema_version": 1, "revision": revision, "enabled": enabled,
            "preferences": {"theme": theme, "accent": "teal", "text_size": "larger",
                            "compact": True, "reduce_motion": True, "favorite_node_ids": ["test-node"]},
            "updated_at": 1800000000, "available_node_ids": ["test-node"]}


class Fixture:
    def __init__(self, scenario, cert, key):
        self.scenario = scenario
        self.counts = Counter()
        self.errors = []
        self.key = None
        self.cancelled = False
        self.document = document(1, True) if scenario == "conflict" else document()
        if scenario == "account-switch":
            self.document = document(1, True, "amoled")
        fixture = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def respond(self, status, value=None, headers=None, raw=None):
                payload = raw if raw is not None else json.dumps(value or {}).encode()
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(payload)))
                self.send_header("Set-Cookie", "cloud-fixture=must-not-be-saved; Path=/; Secure")
                for name, value in (headers or {}).items():
                    self.send_header(name, value)
                self.end_headers()
                try:
                    self.wfile.write(payload)
                except (BrokenPipeError, ConnectionResetError, ssl.SSLEOFError):
                    pass

            def handle_request(self):
                try:
                    fixture.handle(self)
                except AssertionError as error:
                    fixture.errors.append(str(error) or "Protocol assertion")
                    self.respond(400)

            do_GET = handle_request
            do_POST = handle_request
            do_PUT = handle_request
            do_DELETE = handle_request

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.origin = f"https://127.0.0.1:{self.server.server_address[1]}"
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        self.server.socket = tls.wrap_socket(self.server.socket, server_side=True)
        self.thread = Thread(target=self.server.serve_forever, daemon=True)

    def handle(self, request):
        method, path = request.command, request.path
        assert path in (PREFIX + "requests", PREFIX + "access", PREFIX + "settings"), "Unexpected route or leaked secret in URI"
        assert "Cookie" not in request.headers, "Cookie forwarded to native API"
        token = request.headers.get("Authorization", "").removeprefix("Bearer ")
        assert re.fullmatch(r"[A-Za-z0-9_-]{43}", token), "No valid bearer"
        self.counts[method, path] += 1
        count = self.counts[method, path]
        body = json.loads(request.rfile.read(int(request.headers["Content-Length"]))) if method in ("POST", "PUT") else None
        if path == PREFIX + "requests":
            assert method == "POST" and token == "A" * 43
            assert set(body) == {"token_digest"} and re.fullmatch(r"[a-f0-9]{64}", body["token_digest"])
            assert self.key is None or self.key == body["token_digest"], "Retry changed key"
            self.key = body["token_digest"]
            if self.scenario == "cancel-start":
                time.sleep(0.35)
            if self.cancelled:
                return request.respond(409)
            if self.scenario == "lost-start" and count == 1:
                request.connection.shutdown(socket.SHUT_RDWR)
                return
            if self.scenario == "redirect":
                return request.respond(307, headers={"Location": self.origin.replace("127.0.0.1", "localhost") + "/stolen"})
            return request.respond(201, {"state": "awaiting_approval", "code": "C0DE-Q7MZ-2Z6V", "verification_url": self.origin + "/#cloud-native", "expires_in": 300, "interval": 3})
        assert token != "A" * 43, "VPN bearer escaped approval endpoint"
        key = hashlib.sha256(token.encode()).hexdigest()
        assert self.key is None or key == self.key, "Wrong Cloud bearer"
        if path == PREFIX + "access":
            if method == "DELETE":
                self.key = key
                self.cancelled = True
                return request.respond(202, {"state": "revoked"})
            assert method == "GET"
            if self.scenario == "expired":
                return request.respond(401)
            return request.respond(200, {"state": "active", "account_id": 101, "device_name": "Test", "platform": "windows",
                                        "expires_at": 4000000000,
                                        "scopes": ["settings:read", "settings:write"] + (["admin"] if self.scenario == "scope" else [])})
        assert not self.cancelled, "Settings requested after revoke"
        if method == "GET":
            if self.scenario == "bad-json":
                return request.respond(200, raw=json.dumps(self.document).encode().replace(b'"theme": "dark"', b'"theme": "dark", "theme": "amoled"'))
            return request.respond(200, self.document)
        assert method == "PUT" and set(body) == {"revision", "consent", "preferences"}
        assert body["consent"] is True
        assert body["preferences"] == document(0, False, "amoled")["preferences"], "Unsupported prefs were altered"
        if self.scenario == "conflict" and count == 1:
            self.document = document(2, False, "light")
            return request.respond(409)
        if self.document["preferences"] != body["preferences"] or not self.document["enabled"]:
            assert body["revision"] == self.document["revision"], "Revision bypass"
            self.document = document(self.document["revision"] + 1, True, "amoled")
        if self.scenario == "lost-save" and count == 1:
            request.connection.shutdown(socket.SHUT_RDWR)
            return
        # Actual Backend PUT omits GET-only catalog metadata; the editor keeps it.
        return request.respond(200, {key: value for key, value in self.document.items() if key != "available_node_ids"})

    def close(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()


def certificate(directory, name):
    cert, key = directory / (name + ".crt"), directory / (name + ".key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=Cloud fixture",
                    "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost", "-keyout", str(key), "-out", str(cert)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("test_binary")
    args = parser.parse_args()
    cases = ["success", "lost-start", "lost-save", "conflict", "pending-crash", "cancel-start", "account-switch",
             "expired", "scope", "redirect", "bad-json", "vault-failure", "remove-failure", "untrusted"]
    with TemporaryDirectory() as name:
        cert, key = certificate(Path(name), "fixture")
        untrusted, _ = certificate(Path(name), "independent")
        for scenario in cases:
            fixture = Fixture(scenario, cert, key)
            fixture.thread.start()
            try:
                subprocess.run([args.test_binary, scenario, fixture.origin, str(untrusted if scenario == "untrusted" else cert)], check=True, timeout=18)
                assert not fixture.errors, (scenario, fixture.errors)
                if scenario in ("vault-failure", "untrusted"):
                    assert not fixture.counts
                else:
                    assert fixture.cancelled and fixture.counts["DELETE", PREFIX + "access"] >= 1
                if scenario == "scope":
                    assert fixture.counts["GET", PREFIX + "settings"] == 0
                if scenario == "lost-start":
                    assert fixture.counts["POST", PREFIX + "requests"] == 2
                if scenario == "lost-save":
                    assert fixture.document["revision"] == 1 and fixture.counts["PUT", PREFIX + "settings"] == 2
            finally:
                fixture.close()
    print(f"Native Cloud Qt: {len(cases)} real TLS controller scenarios passed; no Windows/DPAPI device claim.")


if __name__ == "__main__":
    main()
