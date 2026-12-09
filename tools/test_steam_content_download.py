"""Runs downloads of the Steam content client (port/linux/src/steam_content)
against content servers on this computer: an item's chunks made by
port/linux/tests/steam_content_download_test.c, served over plain HTTP on
127.0.0.1 by small servers here, and fetched back into a library folder.

- a download killed halfway and started again keeps the chunks it had (each
  checked in place by its SHA-1), fetches only the rest, and ends with every
  file whole; a chunk spoiled on the disk meanwhile is fetched again

No network beyond 127.0.0.1.

SPDX-FileCopyrightText: Milenko x Horrible Dev
SPDX-License-Identifier: MIT
"""
import os
import signal
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from tools.test_steam_content import TESTS, build, compiler  # noqa: E402

CONTENT = "steamapps/workshop/content/976730/777"
DOWNLOADS = "steamapps/workshop/downloads/976730/777"


class ContentServer:
    """a content server on 127.0.0.1: the chunks in folder, each request
    counted by its chunk; delay seconds before each answer"""

    def __init__(self, folder, delay=0.0):
        self.folder = Path(folder)
        self.delay = delay
        self.requests = {}
        self.lock = threading.Lock()
        server = self

        class Handler(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *args):
                pass

            def do_GET(self):
                name = self.path.rsplit("/", 1)[-1]
                with server.lock:
                    server.requests[name] = server.requests.get(name, 0) + 1
                if server.delay:
                    time.sleep(server.delay)
                path = server.folder / name
                if "/chunk/" not in self.path or not path.is_file():
                    self.send_response(404)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                    return
                body = path.read_bytes()
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.http.daemon_threads = True
        self.address = f"127.0.0.1:{self.http.server_address[1]}"
        self.thread = threading.Thread(target=self.http.serve_forever, daemon=True)
        self.thread.start()

    def served(self):
        with self.lock:
            return sum(self.requests.values())

    def close(self):
        self.http.shutdown()
        self.http.server_close()


@pytest.fixture(scope="module")
def driver(tmp_path_factory):
    cc = compiler()
    if not cc or os.name == "nt":
        pytest.skip("no POSIX C compiler")
    directory = tmp_path_factory.mktemp("download")
    binary = directory / "steam_content_download_test"
    build(cc, [TESTS / "steam_content_download_test.c"], binary, directory / "objects", [])
    chunks = directory / "chunks"
    chunks.mkdir()
    made = subprocess.run([str(binary), "make", str(chunks)], capture_output=True, text=True, timeout=60)
    assert made.returncode == 0, made.stdout + made.stderr
    count = int(made.stdout.split()[1])
    return binary, chunks, count


def get(binary, library, servers, timeout=120):
    return subprocess.run([str(binary), "get", str(library), *(server.address for server in servers)],
                          capture_output=True, text=True, timeout=timeout)


def test_download_whole(driver, tmp_path):
    """a download from nothing: every chunk once, every file whole"""
    binary, chunks, count = driver
    server = ContentServer(chunks)
    try:
        result = get(binary, tmp_path, [server])
    finally:
        server.close()
    assert "result 0" in result.stdout and "files ok" in result.stdout, result.stdout + result.stderr
    assert server.served() == count
    assert not (tmp_path / DOWNLOADS).exists()


def test_download_resumes(driver, tmp_path):
    """killed halfway, started again: what it had is kept, the rest fetched"""
    binary, chunks, count = driver
    slow = ContentServer(chunks, delay=0.05)
    process = subprocess.Popen([str(binary), "get", str(tmp_path), slow.address], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
    try:
        deadline = time.monotonic() + 60
        while slow.served() < count // 2 and time.monotonic() < deadline and process.poll() is None:
            time.sleep(0.01)
        # (killed the hard way, as a crash or a force quit)
        process.send_signal(signal.SIGKILL)
        process.wait(timeout=30)
    finally:
        slow.close()
    first = slow.served()
    assert count // 2 <= first < count
    part = tmp_path / DOWNLOADS
    assert (part / "maps" / "one.map").is_file()
    assert not (tmp_path / CONTENT).exists()
    # (a chunk already there spoiled on the disk: fetched again, not kept)
    with open(part / "maps" / "one.map", "r+b") as spoiled:
        spoiled.seek(10)
        byte = spoiled.read(1)
        spoiled.seek(10)
        spoiled.write(bytes([byte[0] ^ 0xFF]))
    server = ContentServer(chunks)
    try:
        result = get(binary, tmp_path, [server])
    finally:
        server.close()
    assert "result 0" in result.stdout and "files ok" in result.stdout, result.stdout + result.stderr
    kept = [line for line in result.stderr.splitlines() if "chunks (" in line and "kept" in line]
    assert kept, result.stderr
    kept_chunks = int(kept[0].split(" chunks (")[0].rsplit(" ", 1)[-1])
    # (the chunks written before the kill were kept: only the rest fetched,
    # the spoiled one among them)
    assert kept_chunks >= first - 4 * 2 - 1, (kept_chunks, first)
    assert server.served() == count - kept_chunks
    assert server.served() < count
    assert not part.exists()


def test_download_installed_again(driver, tmp_path):
    """an item already whole fetched again (an update with nothing new): nothing asked of the servers"""
    binary, chunks, count = driver
    server = ContentServer(chunks)
    try:
        assert "files ok" in get(binary, tmp_path, [server]).stdout
        first = server.served()
        again = get(binary, tmp_path, [server])
    finally:
        server.close()
    assert "result 0" in again.stdout and "files ok" in again.stdout, again.stdout + again.stderr
    assert first == count and server.served() == count


if __name__ == "__main__":
    sys.exit(pytest.main([__file__, "-v"]))
