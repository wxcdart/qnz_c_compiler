#!/usr/bin/env python3
"""Exercise cross-clone landing transitions only on a disposable Git server."""
import base64
import concurrent.futures
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest

from landing_lease import LandingQueue, LOCK, MAIN, Refused, ZERO, token


def git(root, *args):
    return subprocess.run(["git", *args], cwd=root, text=True, capture_output=True,
                          timeout=15, check=True).stdout.strip()


class LandingFixtures(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.remote, self.a, self.b = (self.root / x for x in ("remote.git", "a", "b"))
        git(self.root, "init", "--bare", "-b", "main", str(self.remote))
        git(self.root, "clone", str(self.remote), str(self.a))
        self.base = self.commit(self.a, "base")
        git(self.a, "push", "origin", "HEAD:refs/heads/main")
        git(self.root, "clone", str(self.remote), str(self.b))
        self.head_a = self.commit(self.a, "candidate a")
        self.head_b = self.commit(self.b, "candidate b")
        self.now = 50_000
        self.qa, self.qb = [LandingQueue(x, clock=lambda: self.now)
                            for x in (self.a, self.b)]
        self.ta, self.tb = token(), token()

    @staticmethod
    def commit(path, text):
        (path / "fixture.txt").write_text(text)
        git(path, "add", "fixture.txt")
        git(path, "-c", "user.name=Fixture", "-c", "user.email=fixture@invalid.test",
            "commit", "-qm", text)
        return git(path, "rev-parse", "HEAD")

    def queued(self):
        self.assertEqual(self.qa.enqueue("alice", "a", self.ta)["position"], 1)
        self.assertEqual(self.qb.enqueue("bob", "b", self.tb)["position"], 2)
        return self.qa.acquire(self.ta, 30)["fence"]

    def test_fifo_and_retry(self):
        fa = LandingFixtures.queued(self)
        self.assertEqual(self.qa.enqueue("alice", "a", self.ta)["position"], 1)
        with self.assertRaises(Refused):
            self.qb.acquire(self.tb, 30)
        with self.assertRaises(Refused):
            self.qb.release(self.ta, token(), retry=False)
        self.assertEqual(self.qa.renew(self.ta, fa, 90)["until"], self.now + 90)
        self.qa.release(self.ta, fa, retry=True)
        with self.assertRaises(Refused):
            self.qb.acquire(self.tb, 30)
        replacement = self.qa.acquire(self.ta, 30)["fence"]
        self.assertNotEqual(replacement, fa)
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.qa.land(self.ta, replacement, self.base, self.head_a)
        self.assertEqual(self.qb.ref(MAIN), self.head_a)
        self.assertEqual(self.qb.read()[1]["queue"][0]["id"], self.tb)
        fb = self.qb.acquire(self.tb, 30)["fence"]
        with self.assertRaises(Refused):
            self.qb.land(self.tb, fb, self.base, self.head_b)
        self.assertEqual(self.qb.read()[1]["lease"]["fence"], fb)

    def test_fences_push_if_lease_changes_after_read(self):
        fa = LandingFixtures.queued(self)
        actual_write = self.qa.write
        aclock = self.qa.clock
        self.qa.clock = lambda: 50_000  # Stalled former owner's clock/observation.

        def replace_then_push(*args, **kwargs):
            self.now += 30
            self.qb.acquire(self.tb, 30)
            return actual_write(*args, **kwargs)

        self.qa.write = replace_then_push
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.qa.ref(MAIN), self.base)
        self.assertEqual(self.qb.read()[1]["lease"]["ticket"], self.tb)
        self.qa.clock = aclock

    def test_fences_push_if_lock_deleted_after_read(self):
        fa = LandingFixtures.queued(self)
        actual_write = self.qa.write

        def delete_then_push(*args, **kwargs):
            git(self.remote, "update-ref", "-d", LOCK)
            return actual_write(*args, **kwargs)

        self.qa.write = delete_then_push
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.qa.ref(MAIN), self.base)
        self.assertEqual(self.qa.ref(LOCK), "")

    def test_no_atomic_server_fails_closed(self):
        fa = LandingFixtures.queued(self)
        before = self.qa.ref(LOCK)
        git(self.remote, "config", "receive.advertiseAtomic", "false")
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.qa.ref(MAIN), self.base)
        self.assertEqual(self.qa.ref(LOCK), before)

    def test_non_fast_forward_refused(self):
        fa = LandingFixtures.queued(self)
        before = self.qa.ref(LOCK)
        git(self.b, "push", "origin", "HEAD:refs/heads/main")
        git(self.a, "fetch", "origin", "main")
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.head_b, self.head_a)
        self.assertEqual(self.qa.ref(MAIN), self.head_b)
        self.assertEqual(self.qa.ref(LOCK), before)

    def test_simultaneous_enqueue_and_recovery(self):
        barrier = threading.Barrier(2, timeout=10)
        original = [self.qa.write, self.qb.write]

        def bind(write):
            def wait(*args, **kwargs):
                barrier.wait()
                return write(*args, **kwargs)
            return wait

        self.qa.write, self.qb.write = map(bind, original)
        inputs = [(self.qa, "alice", "a", self.ta), (self.qb, "bob", "b", self.tb)]

        def attempt(args):
            q, *params = args
            try:
                return q.enqueue(*params)["ticket"]
            except Refused:
                return None

        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            winners = [x for x in pool.map(attempt, inputs) if x]
        self.assertEqual(len(winners), 1)
        self.qa.write, self.qb.write = original
        loser = next(x for x in inputs if x[-1] != winners[0])
        self.assertEqual(attempt(loser), loser[-1])
        self.assertEqual([x["id"] for x in self.qa.read()[1]["queue"]], [winners[0], loser[-1]])

    def test_expiry_cancel_and_split_remote(self):
        fa = LandingFixtures.queued(self)
        self.now += 30
        with self.assertRaises(Refused):
            self.qa.renew(self.ta, fa, 30)
        self.qb.cancel(self.tb)
        self.assertEqual(self.qa.read()[1]["queue"], [])
        git(self.a, "remote", "set-url", "--push", "origin", str(self.b))
        with self.assertRaises(Refused):
            LandingQueue(self.a)


class FakeApi:
    """In-memory GitHub API with updateRefs CAS and atomicity semantics."""

    repo = "fixture/landing-lease"

    def __init__(self, base, base_tree):
        self.refs = {MAIN: base}
        self.blobs = {}
        self.trees = {base_tree: {"fixture.txt": ("100644", "blob", "0" * 40)}}
        self.commits = {base: {"tree": base_tree, "parents": []}}
        self.counter = 0

    @staticmethod
    def _sha(kind, raw):
        return hashlib.sha1(b"%s %d\0" % (kind, len(raw)) + raw).hexdigest()

    def _tree_sha(self, entries):
        raw = b"".join(b"%s %s\0" % (mode.encode(), path.encode())
                       + bytes.fromhex(sha)
                       for path, (mode, _kind, sha) in sorted(entries.items()))
        return self._sha(b"tree", raw)

    def request(self, method, path, payload=None):
        parts = path.split("/")
        if method == "GET" and "/git/refs/" in path:
            name = "refs/" + path.split("/git/refs/", 1)[1]
            if name not in self.refs:
                return 404, {}
            return 200, {"object": {"sha": self.refs[name], "type": "commit"}}
        if method == "DELETE" and "/git/refs/" in path:
            name = "refs/" + path.split("/git/refs/", 1)[1]
            if name not in self.refs:
                return 404, {}
            del self.refs[name]
            return 204, {}
        kind, oid = (parts[-2], parts[-1]) if method == "GET" else ("git", parts[-1])
        if method == "GET" and kind == "commits" and oid in self.commits:
            return 200, {"tree": {"sha": self.commits[oid]["tree"]}}
        if method == "GET" and kind == "trees" and oid in self.trees:
            return 200, {"tree": [{"path": p, "mode": m, "type": t, "sha": s}
                                  for p, (m, t, s) in self.trees[oid].items()]}
        if method == "GET" and kind == "blobs" and oid in self.blobs:
            return 200, {"encoding": "base64",
                         "content": base64.b64encode(self.blobs[oid]).decode()}
        if method == "POST" and oid == "blobs":
            raw = base64.b64decode(payload["content"])
            oid = self._sha(b"blob", raw)
            self.blobs[oid] = raw
            return 201, {"sha": oid}
        if method == "POST" and oid == "trees":
            entries = dict(self.trees.get(payload.get("base_tree"), {}))
            for entry in payload["tree"]:
                if entry["sha"] is None:
                    entries.pop(entry["path"], None)
                else:
                    entries[entry["path"]] = (entry["mode"], entry["type"],
                                              entry["sha"])
            oid = self._tree_sha(entries)
            self.trees[oid] = entries
            return 201, {"sha": oid}
        if method == "POST" and oid == "commits":
            self.counter += 1
            oid = hashlib.sha1(json.dumps(payload, sort_keys=True).encode()
                               + str(self.counter).encode()).hexdigest()
            self.commits[oid] = {"tree": payload["tree"],
                                 "parents": payload["parents"]}
            return 201, {"sha": oid}
        return 404, {}

    def call(self, method, path, payload=None, ok=(200, 201)):
        status, body = self.request(method, path, payload)
        if status not in ok:
            raise Refused(f"fake API {method} {path} returned {status}")
        return body

    def _ancestor(self, want, oid):
        seen, stack = set(), [oid]
        while stack:
            current = stack.pop()
            if current == want:
                return True
            if current in seen or current not in self.commits:
                continue
            seen.add(current)
            stack.extend(self.commits[current]["parents"])
        return False

    def update_refs(self, updates):
        for update in updates:
            current = self.refs.get(update["name"], ZERO)
            if current != update["beforeOid"]:
                raise Refused("stale beforeOid")
            if update["afterOid"] not in self.commits:
                raise Refused("afterOid is not a commit")
            if not update["force"] and not self._ancestor(
                    update["beforeOid"], update["afterOid"]):
                raise Refused("not a fast-forward")
        for update in updates:
            self.refs[update["name"]] = update["afterOid"]


class ApiFixtures(unittest.TestCase):
    def setUp(self):
        self.commit = LandingFixtures.commit
        LandingFixtures.setUp(self)
        base_tree = git(self.a, "rev-parse", f"{self.base}^{{tree}}")
        self.api = FakeApi(self.base, base_tree)
        self.qa = LandingQueue(self.a, clock=lambda: self.now, api=self.api)
        self.qb = LandingQueue(self.b, clock=lambda: self.now, api=self.api)

    def test_api_fifo_land_and_fence(self):
        fa = LandingFixtures.queued(self)
        with self.assertRaises(Refused):
            self.qa.land(self.ta, token(), self.base, self.head_a)
        result = self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.api.refs[MAIN], result["landed"])
        # The uploaded tip carries the tested tree.
        want = git(self.a, "rev-parse", f"{self.head_a}^{{tree}}")
        self.assertEqual(self.api.commits[result["landed"]]["tree"], want)
        self.assertEqual(self.qb.read()[1]["queue"][0]["id"], self.tb)
        fb = self.qb.acquire(self.tb, 30)["fence"]
        with self.assertRaises(Refused):
            self.qb.land(self.tb, fb, self.base, self.head_b)

    def test_api_stale_lease_rejects_both_updates(self):
        fa = LandingFixtures.queued(self)
        # Another writer replaces the lock state after our read.
        self.api.refs[LOCK] = self.base
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.api.refs[MAIN], self.base)


class ApiLegacyFixtures(unittest.TestCase):
    def setUp(self):
        self.commit = LandingFixtures.commit
        LandingFixtures.setUp(self)
        base_tree = git(self.a, "rev-parse", f"{self.base}^{{tree}}")
        self.api = FakeApi(self.base, base_tree)
        self.qa = LandingQueue(self.a, clock=lambda: self.now, api=self.api)

    def seed_blob(self, queue):
        state = {"version": 1, "generation": "0" * 32, "queue": queue,
                 "lease": None}
        raw = json.dumps(state).encode()
        oid = FakeApi._sha(b"blob", raw)
        self.api.blobs[oid] = raw
        self.api.refs[LOCK] = oid
        return oid

    def test_empty_blob_queue_converts_on_enqueue(self):
        self.seed_blob([])
        self.assertEqual(self.qa.enqueue("alice", "a", self.ta)["position"], 1)
        self.assertIn(self.api.refs[LOCK], self.api.commits)
        self.assertEqual(self.qa.read()[1]["queue"][0]["id"], self.ta)

    def test_live_blob_queue_refuses_api_write(self):
        entry = {"id": self.tb, "owner": "bob", "lane": "b",
                 "until": self.now + 7200}
        oid = self.seed_blob([entry])
        with self.assertRaises(Refused):
            self.qa.enqueue("alice", "a", self.ta)
        self.assertEqual(self.api.refs[LOCK], oid)


class LegacyStateFixtures(unittest.TestCase):
    def setUp(self):
        self.commit = LandingFixtures.commit
        LandingFixtures.setUp(self)
    def test_blob_state_reads_and_converts_to_commit(self):
        state = {"version": 1, "generation": "0" * 32, "queue": [], "lease": None}
        proc = subprocess.run(["git", "hash-object", "-w", "--stdin"], cwd=self.a,
                              input=json.dumps(state).encode(),
                              capture_output=True, check=True)
        blob = proc.stdout.decode().strip()
        git(self.a, "push", "origin", f"{blob}:{LOCK}")
        self.assertEqual(self.qa.read()[1]["queue"], [])
        self.qa.enqueue("alice", "a", self.ta)
        oid = self.qa.ref(LOCK)
        self.assertEqual(git(self.remote, "cat-file", "-t", oid), "commit")
        self.assertEqual(self.qb.read()[1]["queue"][0]["id"], self.ta)


class ClaimsCheckFixtures(unittest.TestCase):
    """Sprint 1420: land() runs the candidate tree's claims checker
    before any queue write or push, fail closed."""

    def setUp(self):
        self.commit = LandingFixtures.commit
        LandingFixtures.setUp(self)

    def queued(self):
        self.qa.enqueue("alice", "a", self.ta)
        self.qb.enqueue("bob", "b", self.tb)
        return self.qa.acquire(self.ta, 30)["fence"]

    def candidate(self, checker_body):
        (self.a / "tools/verify").mkdir(parents=True)
        (self.a / "tools/verify/check_claims.py").write_text(checker_body)
        (self.a / "in-flight").mkdir()
        (self.a / "in-flight/README.md").write_text("claims\n")
        git(self.a, "add", "-A")
        git(self.a, "-c", "user.name=Fixture",
            "-c", "user.email=fixture@invalid.test",
            "commit", "-qm", "candidate with claim system")
        return git(self.a, "rev-parse", "HEAD")

    def test_failing_claims_check_refuses_before_push(self):
        head = self.candidate("import sys; print('ERROR bad subject');"
                              " sys.exit(1)\n")
        fence = self.queued()
        before = self.qa.ref(LOCK)
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fence, self.base, head)
        self.assertEqual(self.qa.ref(MAIN), self.base)
        self.assertEqual(self.qa.ref(LOCK), before)

    def test_passing_claims_check_lands(self):
        head = self.candidate("print('check_claims: PASS')\n")
        fence = self.queued()
        self.qa.land(self.ta, fence, self.base, head)
        self.assertEqual(self.qb.ref(MAIN), head)


if __name__ == "__main__":
    unittest.main(verbosity=2)
