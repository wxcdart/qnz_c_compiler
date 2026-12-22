#!/usr/bin/env python3
"""Exercise cross-clone landing transitions only on a disposable Git server."""
import concurrent.futures
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest

from landing_lease import LandingQueue, LOCK, MAIN, Refused, token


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
        fa = self.queued()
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
        fa = self.queued()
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
        fa = self.queued()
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
        fa = self.queued()
        before = self.qa.ref(LOCK)
        git(self.remote, "config", "receive.advertiseAtomic", "false")
        with self.assertRaises(Refused):
            self.qa.land(self.ta, fa, self.base, self.head_a)
        self.assertEqual(self.qa.ref(MAIN), self.base)
        self.assertEqual(self.qa.ref(LOCK), before)

    def test_non_fast_forward_refused(self):
        fa = self.queued()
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
        fa = self.queued()
        self.now += 30
        with self.assertRaises(Refused):
            self.qa.renew(self.ta, fa, 30)
        self.qb.cancel(self.tb)
        self.assertEqual(self.qa.read()[1]["queue"], [])
        git(self.a, "remote", "set-url", "--push", "origin", str(self.b))
        with self.assertRaises(Refused):
            LandingQueue(self.a)


if __name__ == "__main__":
    unittest.main(verbosity=2)
