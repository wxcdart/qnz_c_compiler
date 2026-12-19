#!/usr/bin/env python3
"""
Sprint 826: Pinned mbedTLS 3.6.2 x86-64 smoke gate.

Downloads (or reuses cached) mbedtls-3.6.2.tar.bz2, verifies its SHA-256,
configures with MBEDTLS_HAVE_ASM / MBEDTLS_HAVE_TIME / MBEDTLS_HAVE_TIME_DATE
disabled, builds libmbedcrypto.a + libmbedx509.a with ZeroCC at -O0, -O2, and
-O3, and links + runs a self-checking C smoke harness exercising:
  - SHA-256 (one-shot + streaming) against NIST test vectors
  - AES-128-GCM (encrypt+tag, decrypt, tampered-tag rejection) against NIST SP 800-38D
"""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

ROOT = find_repo_root()
ZEROCC = ROOT / "build" / "bin" / "zerocc"

MBEDTLS_VERSION = "3.6.2"
MBEDTLS_URL = (
    f"https://github.com/Mbed-TLS/mbedtls/releases/download/"
    f"mbedtls-{MBEDTLS_VERSION}/mbedtls-{MBEDTLS_VERSION}.tar.bz2"
)
MBEDTLS_SHA256 = "8b54fb9bcf4d5a7078028e0520acddefb7900b3e66fec7f7175bb5b7d85ccdca"
TARBALL_CACHE = Path("/tmp/zerocc_tarball_cache")

SMOKE_C = r"""
#include <stdio.h>
#include <string.h>
#include "mbedtls/sha256.h"
#include "mbedtls/gcm.h"

static int check_hex(const char *label, const unsigned char *got,
                     const unsigned char *exp, size_t len) {
    if (memcmp(got, exp, len) != 0) {
        fprintf(stderr, "FAIL %s\n", label);
        return 1;
    }
    return 0;
}

static int test_sha256(void) {
    unsigned char out[32];

    /* NIST: SHA-256("") */
    static const unsigned char exp_empty[32] = {
        0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
        0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55
    };
    if (mbedtls_sha256((const unsigned char *)"", 0, out, 0) != 0) return 1;
    if (check_hex("sha256_empty", out, exp_empty, 32)) return 1;

    /* NIST: SHA-256("abc") */
    static const unsigned char exp_abc[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    if (mbedtls_sha256((const unsigned char *)"abc", 3, out, 0) != 0) return 1;
    if (check_hex("sha256_abc", out, exp_abc, 32)) return 1;

    /* Streaming SHA-256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") */
    static const unsigned char msg[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static const unsigned char exp_multi[32] = {
        0x24,0x8d,0x6a,0x61,0xd2,0x06,0x38,0xb8,0xe5,0xc0,0x26,0x93,0x0c,0x3e,0x60,0x39,
        0xa3,0x3c,0xe4,0x59,0x64,0xff,0x21,0x67,0xf6,0xec,0xed,0xd4,0x19,0xdb,0x06,0xc1
    };
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    if (mbedtls_sha256_starts(&ctx, 0) != 0) return 1;
    if (mbedtls_sha256_update(&ctx, msg, 24) != 0) return 1;
    if (mbedtls_sha256_update(&ctx, msg + 24, sizeof(msg) - 1 - 24) != 0) return 1;
    if (mbedtls_sha256_finish(&ctx, out) != 0) return 1;
    mbedtls_sha256_free(&ctx);
    if (check_hex("sha256_streaming", out, exp_multi, 32)) return 1;

    return 0;
}

static int test_aes_gcm(void) {
    /* NIST SP 800-38D Test Case 3 (128-bit key, 128-bit PT, 96-bit IV, no AAD) */
    static const unsigned char key[16] = {
        0xfe,0xff,0xe9,0x92,0x86,0x65,0x73,0x1c,0x6d,0x6a,0x8f,0x94,0x67,0x30,0x83,0x08
    };
    static const unsigned char iv[12] = {
        0xca,0xfe,0xba,0xbe,0xfa,0xce,0xdb,0xad,0xde,0xca,0xf8,0x88
    };
    static const unsigned char pt[64] = {
        0xd9,0x31,0x32,0x25,0xf8,0x84,0x06,0xe5,0xa5,0x59,0x09,0xc5,0xaf,0xf5,0x26,0x9a,
        0x86,0xa7,0xa9,0x53,0x15,0x34,0xf7,0xda,0x2e,0x4c,0x30,0x3d,0x8a,0x31,0x8a,0x72,
        0x1c,0x3c,0x0c,0x95,0x95,0x68,0x09,0x53,0x2f,0xcf,0x0e,0x24,0x49,0xa6,0xb5,0x25,
        0xb1,0x6a,0xed,0xf5,0xaa,0x0d,0xe6,0x57,0xba,0x63,0x7b,0x39,0x1a,0xaf,0xd2,0x55
    };
    static const unsigned char exp_ct[64] = {
        0x42,0x83,0x1e,0xc2,0x21,0x77,0x74,0x24,0x4b,0x72,0x21,0xb7,0x84,0xd0,0xd4,0x9c,
        0xe3,0xaa,0x21,0x2f,0x2c,0x02,0xa4,0xe0,0x35,0xc1,0x7e,0x23,0x29,0xac,0xa1,0x2e,
        0x21,0xd5,0x14,0xb2,0x54,0x66,0x93,0x1c,0x7d,0x8f,0x6a,0x5a,0xac,0x84,0xaa,0x05,
        0x1b,0xa3,0x0b,0x39,0x6a,0x0a,0xac,0x97,0x3d,0x58,0xe0,0x91,0x47,0x3f,0x59,0x85
    };
    static const unsigned char exp_tag[16] = {
        0x4d,0x5c,0x2a,0xf3,0x27,0xcd,0x64,0xa6,0x2c,0xf3,0x5a,0xbd,0x2b,0xa6,0xfa,0xb4
    };

    unsigned char ct[64], dec[64], tag[16];
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    if (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 128) != 0) return 1;
    if (mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, sizeof(pt),
                                  iv, sizeof(iv), NULL, 0, pt, ct,
                                  sizeof(tag), tag) != 0) return 1;
    if (check_hex("gcm_ct", ct, exp_ct, sizeof(ct))) return 1;
    if (check_hex("gcm_tag", tag, exp_tag, sizeof(tag))) return 1;

    if (mbedtls_gcm_auth_decrypt(&gcm, sizeof(ct), iv, sizeof(iv),
                                 NULL, 0, tag, sizeof(tag), ct, dec) != 0) return 1;
    if (check_hex("gcm_dec", dec, pt, sizeof(pt))) return 1;

    tag[0] ^= 0x01;
    if (mbedtls_gcm_auth_decrypt(&gcm, sizeof(ct), iv, sizeof(iv),
                                 NULL, 0, tag, sizeof(tag), ct, dec) == 0) {
        fprintf(stderr, "FAIL gcm_tamper_accepted\n");
        return 1;
    }
    mbedtls_gcm_free(&gcm);
    return 0;
}

int main(void) {
    if (test_sha256() != 0) return 1;
    if (test_aes_gcm() != 0) return 2;
    printf("mbedtls_smoke OK\n");
    return 0;
}
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball() -> Path:
    TARBALL_CACHE.mkdir(parents=True, exist_ok=True)
    tb = TARBALL_CACHE / f"mbedtls-{MBEDTLS_VERSION}.tar.bz2"
    if tb.exists() and sha256_file(tb) == MBEDTLS_SHA256:
        return tb
    tmp = tb.with_suffix(".tmp")
    urllib.request.urlretrieve(MBEDTLS_URL, tmp)
    got = sha256_file(tmp)
    if got != MBEDTLS_SHA256:
        tmp.unlink(missing_ok=True)
        raise RuntimeError(f"SHA-256 mismatch: got {got}, expected {MBEDTLS_SHA256}")
    tmp.replace(tb)
    return tb


def run_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"mbedtls_o{opt}_") as td:
        work = Path(td)
        subprocess.run(["tar", "-xjf", str(tarball), "-C", str(work)], check=True)
        src = work / f"mbedtls-{MBEDTLS_VERSION}"
        for sym in ("MBEDTLS_HAVE_ASM", "MBEDTLS_AESNI_C", "MBEDTLS_HAVE_TIME", "MBEDTLS_HAVE_TIME_DATE"):
            subprocess.run(
                [sys.executable, "scripts/config.py", "unset", sym],
                cwd=str(src),
                check=True,
                stdout=subprocess.DEVNULL,
            )

        bdir = work / "build"
        bdir.mkdir()
        subprocess.run(
            [
                "cmake",
                str(src),
                f"-DCMAKE_C_COMPILER={ZEROCC}",
                f"-DCMAKE_C_FLAGS=-O{opt}",
                "-DENABLE_TESTING=OFF",
                "-DENABLE_PROGRAMS=OFF",
            ],
            cwd=str(bdir),
            check=True,
            stdout=subprocess.DEVNULL,
        )
        jobs = str(min(os.cpu_count() or 4, 4))
        subprocess.run(
            ["make", f"-j{jobs}", "mbedcrypto", "mbedx509"],
            cwd=str(bdir),
            check=True,
            stdout=subprocess.DEVNULL,
        )

        smoke_c = work / "smoke.c"
        smoke_bin = work / "smoke"
        smoke_c.write_text(SMOKE_C)
        subprocess.run(
            [
                str(ZEROCC),
                f"-O{opt}",
                f"-I{src / 'include'}",
                str(smoke_c),
                str(bdir / "library" / "libmbedcrypto.a"),
                str(bdir / "3rdparty" / "everest" / "libeverest.a"),
                str(bdir / "3rdparty" / "p256-m" / "libp256m.a"),
                "-o",
                str(smoke_bin),
            ],
            check=True,
        )
        res = subprocess.run([str(smoke_bin)], capture_output=True, text=True, check=True)
        if "mbedtls_smoke OK" not in res.stdout:
            raise RuntimeError(f"-O{opt} unexpected stdout: {res.stdout!r}")
        print(f"  [PASS] mbedTLS {MBEDTLS_VERSION} -O{opt}: {res.stdout.strip()}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", nargs="+", type=int, default=[0, 2, 3])
    args = ap.parse_args()

    if not ZEROCC.exists():
        print(f"missing {ZEROCC}; run make build/bin/zerocc", file=sys.stderr)
        return 1

    tarball = ensure_tarball()
    print(f"mbedTLS {MBEDTLS_VERSION} smoke gate (levels={args.levels})")
    for opt in args.levels:
        run_level(tarball, opt)
    return 0


if __name__ == "__main__":
    sys.exit(main())
