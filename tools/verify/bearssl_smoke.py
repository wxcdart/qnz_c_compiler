#!/usr/bin/env python3
"""Vendored BearSSL x86-64 O0/O2/O3 build + crypto/PEM/TLS smoke gate."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

ROOT = find_repo_root()
BEARSSL_DIR = ROOT / "third_party" / "vendor" / "bearssl"
BEARSSL_UPSTREAM_VERSION = "0.6"
BEARSSL_UPSTREAM_URL = "https://bearssl.org/bearssl-0.6.tar.gz"
BEARSSL_UPSTREAM_SHA256 = (
    "6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14"
)
UPSTREAM_CRYPTO_SUITES = [
    "MD5", "SHA1", "SHA224", "SHA256", "SHA384", "SHA512", "MD5_SHA1",
    "multihash", "HMAC", "HKDF", "HMAC_DRBG", "AESCTR_DRBG", "PRF",
    "AES_big", "AES_small", "AES_ct", "AES_ct64",
    "AES_CTRCBC_big", "AES_CTRCBC_small", "AES_CTRCBC_ct", "AES_CTRCBC_ct64",
    "DES_tab", "DES_ct", "ChaCha20_ct",
    "Poly1305_ctmul", "Poly1305_ctmul32", "Poly1305_i15",
    "RSA_i32",
    "GHASH_ctmul", "GHASH_ctmul32", "GHASH_ctmul64",
    "CCM", "EAX", "GCM",
    "EC_prime_i15", "EC_prime_i31", "EC_p256_m15", "EC_p256_m31",
    "EC_c25519_i15", "EC_c25519_i31", "EC_c25519_m15", "EC_c25519_m31",
    "ECDSA_i15", "ECDSA_i31", "modpow_i31", "modpow_i62",
]

HARNESS_C = r"""
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "bearssl.h"

static void print_hex(const char *label, const unsigned char *buf, size_t len) {
    printf("%s:", label);
    for (size_t i = 0; i < len; i++) {
        printf("%02x", buf[i]);
    }
    printf("\n");
}

static void check_hashes(void) {
    unsigned char out[64];
    br_sha256_context s256;
    br_sha256_init(&s256);
    br_sha256_update(&s256, "abc", 3);
    br_sha256_out(&s256, out);
    print_hex("sha256_abc", out, 32);

    br_sha512_context s512;
    br_sha512_init(&s512);
    br_sha512_update(&s512, "abc", 3);
    br_sha512_out(&s512, out);
    print_hex("sha512_abc", out, 64);

    br_sha1_context s1;
    br_sha1_init(&s1);
    br_sha1_update(&s1, "abc", 3);
    br_sha1_out(&s1, out);
    print_hex("sha1_abc", out, 20);

    br_md5_context m5;
    br_md5_init(&m5);
    br_md5_update(&m5, "abc", 3);
    br_md5_out(&m5, out);
    print_hex("md5_abc", out, 16);
}

static void check_hmac_hkdf_drbg(void) {
    unsigned char key[16];
    for (size_t i = 0; i < sizeof key; i++) key[i] = (unsigned char)(i + 1);

    br_hmac_key_context kc;
    br_hmac_key_init(&kc, &br_sha256_vtable, key, sizeof key);
    br_hmac_context hc;
    br_hmac_init(&hc, &kc, 0);
    br_hmac_update(&hc, "hello bearssl", 13);
    unsigned char mac[32];
    size_t mac_len = br_hmac_out(&hc, mac);
    print_hex("hmac_sha256", mac, mac_len);

    br_hkdf_context hk;
    br_hkdf_init(&hk, &br_sha256_vtable, "salt", 4);
    br_hkdf_inject(&hk, key, sizeof key);
    br_hkdf_flip(&hk);
    unsigned char okm[32];
    br_hkdf_produce(&hk, "info", 4, okm, sizeof okm);
    print_hex("hkdf_sha256", okm, sizeof okm);

    br_hmac_drbg_context rng;
    br_hmac_drbg_init(&rng, &br_sha256_vtable, "seed-material-0123456789", 24);
    unsigned char rnd[32];
    br_hmac_drbg_generate(&rng, rnd, sizeof rnd);
    print_hex("hmac_drbg", rnd, sizeof rnd);
}

static int check_aead(void) {
    unsigned char key[16];
    unsigned char iv[12];
    unsigned char aad[5] = { 1, 2, 3, 4, 5 };
    unsigned char pt[23];
    unsigned char buf[23];
    unsigned char tag[16];
    for (size_t i = 0; i < sizeof key; i++) key[i] = (unsigned char)(0xA0 + i);
    for (size_t i = 0; i < sizeof iv; i++) iv[i] = (unsigned char)(0x10 + i);
    for (size_t i = 0; i < sizeof pt; i++) pt[i] = (unsigned char)(0x30 + i);

    memcpy(buf, pt, sizeof pt);
    br_aes_ct_ctr_keys aes_ctr;
    br_aes_ct_ctr_init(&aes_ctr, key, sizeof key);
    br_gcm_context gcm;
    br_gcm_init(&gcm, &aes_ctr.vtable, br_ghash_ctmul32);
    br_gcm_reset(&gcm, iv, sizeof iv);
    br_gcm_aad_inject(&gcm, aad, sizeof aad);
    br_gcm_flip(&gcm);
    br_gcm_run(&gcm, 1, buf, sizeof buf);
    br_gcm_get_tag(&gcm, tag);
    print_hex("aes_gcm_ct", buf, sizeof buf);
    print_hex("aes_gcm_tag", tag, sizeof tag);

    br_gcm_reset(&gcm, iv, sizeof iv);
    br_gcm_aad_inject(&gcm, aad, sizeof aad);
    br_gcm_flip(&gcm);
    br_gcm_run(&gcm, 0, buf, sizeof buf);
    if (!br_gcm_check_tag(&gcm, tag) || memcmp(buf, pt, sizeof pt) != 0) {
        fprintf(stderr, "FAIL: aes-gcm decrypt/verify\n");
        return 1;
    }
    tag[0] ^= 1;
    if (br_gcm_check_tag(&gcm, tag) != 0) {
        fprintf(stderr, "FAIL: aes-gcm tamper not detected\n");
        return 1;
    }

    unsigned char ckey[32];
    for (size_t i = 0; i < sizeof ckey; i++) ckey[i] = (unsigned char)(0x50 + i);
    memcpy(buf, pt, sizeof pt);
    br_poly1305_ctmul_run(ckey, iv, buf, sizeof buf, aad, sizeof aad, tag,
                          br_chacha20_ct_run, 1);
    print_hex("chacha_poly_ct", buf, sizeof buf);
    print_hex("chacha_poly_tag", tag, sizeof tag);

    unsigned char tag2[16];
    br_poly1305_ctmul_run(ckey, iv, buf, sizeof buf, aad, sizeof aad, tag2,
                          br_chacha20_ct_run, 0);
    if (memcmp(tag, tag2, 16) != 0 || memcmp(buf, pt, sizeof pt) != 0) {
        fprintf(stderr, "FAIL: chacha20-poly1305 decrypt/verify\n");
        return 1;
    }
    return 0;
}

static int check_ec_rsa(void) {
    br_hmac_drbg_context rng;
    br_hmac_drbg_init(&rng, &br_sha256_vtable, "ec-rsa-seed-0123456789abcdef", 28);

    const br_ec_impl *ec = &br_ec_prime_i31;
    unsigned char sk_a[32], sk_b[32];
    unsigned char pk_a[65], pk_b[65];
    br_ec_private_key k_a, k_b;
    size_t ka_len = br_ec_keygen(&rng.vtable, ec, &k_a, sk_a, BR_EC_secp256r1);
    size_t kb_len = br_ec_keygen(&rng.vtable, ec, &k_b, sk_b, BR_EC_secp256r1);
    if (ka_len == 0 || kb_len == 0) {
        fprintf(stderr, "FAIL: br_ec_keygen\n");
        return 1;
    }
    size_t pa_len = br_ec_compute_pub(ec, NULL, pk_a, &k_a);
    size_t pb_len = br_ec_compute_pub(ec, NULL, pk_b, &k_b);
    if (pa_len != 65 || pb_len != 65) {
        fprintf(stderr, "FAIL: br_ec_compute_pub\n");
        return 1;
    }

    unsigned char ss_a[65], ss_b[65];
    memcpy(ss_a, pk_b, pb_len);
    memcpy(ss_b, pk_a, pa_len);
    size_t xoff = 0, xlen = 0;
    if (!ec->mul(ss_a, pb_len, k_a.x, k_a.xlen, BR_EC_secp256r1) ||
        !ec->mul(ss_b, pa_len, k_b.x, k_b.xlen, BR_EC_secp256r1)) {
        fprintf(stderr, "FAIL: ecdh mul\n");
        return 1;
    }
    xoff = ec->xoff(BR_EC_secp256r1, &xlen);
    if (memcmp(ss_a + xoff, ss_b + xoff, xlen) != 0) {
        fprintf(stderr, "FAIL: ecdh shared secret mismatch\n");
        return 1;
    }
    print_hex("ecdh_p256", ss_a + xoff, xlen);

    unsigned char hash[32];
    br_sha256_context s256;
    br_sha256_init(&s256);
    br_sha256_update(&s256, "sign-me", 7);
    br_sha256_out(&s256, hash);

    unsigned char sig[64];
    size_t sig_len = br_ecdsa_i31_sign_raw(ec, &br_sha256_vtable, hash, &k_a, sig);
    if (sig_len != 64) {
        fprintf(stderr, "FAIL: ecdsa sign\n");
        return 1;
    }
    br_ec_public_key pub_a = { BR_EC_secp256r1, pk_a, pa_len };
    if (!br_ecdsa_i31_vrfy_raw(ec, hash, sizeof hash, &pub_a, sig, sig_len)) {
        fprintf(stderr, "FAIL: ecdsa verify\n");
        return 1;
    }
    sig[0] ^= 1;
    if (br_ecdsa_i31_vrfy_raw(ec, hash, sizeof hash, &pub_a, sig, sig_len)) {
        fprintf(stderr, "FAIL: ecdsa bad sig accepted\n");
        return 1;
    }

    br_rsa_private_key rsa_sk;
    br_rsa_public_key rsa_pk;
    unsigned char rsa_kbuf_priv[BR_RSA_KBUF_PRIV_SIZE(1024)];
    unsigned char rsa_kbuf_pub[BR_RSA_KBUF_PUB_SIZE(1024)];
    if (!br_rsa_i31_keygen(&rng.vtable, &rsa_sk, rsa_kbuf_priv,
                           &rsa_pk, rsa_kbuf_pub, 1024, 65537)) {
        fprintf(stderr, "FAIL: br_rsa_i31_keygen\n");
        return 1;
    }
    unsigned char rsa_sig[128];
    if (!br_rsa_i31_pkcs1_sign(BR_HASH_OID_SHA256, hash, sizeof hash, &rsa_sk, rsa_sig)) {
        fprintf(stderr, "FAIL: br_rsa_i31_pkcs1_sign\n");
        return 1;
    }
    unsigned char vrfy_hash[32];
    if (!br_rsa_i31_pkcs1_vrfy(rsa_sig, sizeof rsa_sig, BR_HASH_OID_SHA256,
                               sizeof vrfy_hash, &rsa_pk, vrfy_hash) ||
        memcmp(vrfy_hash, hash, sizeof hash) != 0) {
        fprintf(stderr, "FAIL: br_rsa_i31_pkcs1_vrfy\n");
        return 1;
    }
    printf("ec_rsa: ok\n");
    return 0;
}

static unsigned char pem_out[64];
static size_t pem_out_len = 0;

static void pem_dest(void *ctx, const void *src, size_t len) {
    (void)ctx;
    if (pem_out_len + len <= sizeof pem_out) {
        memcpy(pem_out + pem_out_len, src, len);
        pem_out_len += len;
    }
}

static int check_pem_and_ssl_init(void) {
    const char *pem =
        "-----BEGIN TEST DATA-----\n"
        "SGVsbG8gQmVhclNTTC4=\n"
        "-----END TEST DATA-----\n";
    br_pem_decoder_context pc;
    br_pem_decoder_init(&pc);
    br_pem_decoder_setdest(&pc, pem_dest, NULL);
    const unsigned char *p = (const unsigned char *)pem;
    size_t rem = strlen(pem);
    int saw_begin = 0, saw_end = 0;
    while (rem > 0) {
        size_t u = br_pem_decoder_push(&pc, p, rem);
        p += u;
        rem -= u;
        int ev = br_pem_decoder_event(&pc);
        if (ev == BR_PEM_BEGIN_OBJ) {
            saw_begin = 1;
        } else if (ev == BR_PEM_END_OBJ) {
            saw_end = 1;
        } else if (ev == BR_PEM_ERROR) {
            fprintf(stderr, "FAIL: pem error\n");
            return 1;
        }
    }
    if (!saw_begin || !saw_end || pem_out_len != 14 ||
        memcmp(pem_out, "Hello BearSSL.", 14) != 0) {
        fprintf(stderr, "FAIL: pem decode\n");
        return 1;
    }
    printf("pem: ok\n");

    br_ssl_client_context sc;
    br_x509_minimal_context xc;
    unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
    br_ssl_client_init_full(&sc, &xc, NULL, 0);
    br_ssl_engine_set_buffer(&sc.eng, iobuf, sizeof iobuf, 1);
    if (!br_ssl_client_reset(&sc, "example.com", 0)) {
        fprintf(stderr, "FAIL: br_ssl_client_reset\n");
        return 1;
    }
    size_t rec_len = 0;
    unsigned char *rec = br_ssl_engine_sendrec_buf(&sc.eng, &rec_len);
    if (!rec || rec_len < 5 || rec[0] != 0x16) {
        fprintf(stderr, "FAIL: ClientHello record\n");
        return 1;
    }
    printf("ssl_client_hello: ok (record_type=0x%02x)\n", rec[0]);
    return 0;
}

int main(void) {
    check_hashes();
    check_hmac_hkdf_drbg();
    if (check_aead() != 0) return 1;
    if (check_ec_rsa() != 0) return 1;
    if (check_pem_and_ssl_init() != 0) return 1;
    printf("BEARSSL_SMOKE_OK\n");
    return 0;
}
"""


def compile_zerocc_obj(args: tuple[Path, Path, Path, int, Path]) -> tuple[Path, int, str]:
    zerocc, stub_dir, src, level, obj = args
    res = subprocess.run(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-O{level}",
            f"-I{BEARSSL_DIR}",
            f"-I{stub_dir}",
            "-c",
            str(src),
            "-o",
            str(obj),
        ],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    return src, res.returncode, res.stderr.strip()


def compile_gcc_obj(args: tuple[str, Path, Path, Path]) -> tuple[Path, int, str]:
    gcc_bin, stub_dir, src, obj = args
    res = subprocess.run(
        [
            gcc_bin,
            "-std=gnu11",
            "-O2",
            f"-I{BEARSSL_DIR}",
            f"-I{stub_dir}",
            "-c",
            str(src),
            "-o",
            str(obj),
        ],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    return src, res.returncode, res.stderr.strip()


def build_and_run_gcc(
    gcc_bin: str,
    srcs: list[Path],
    stub_dir: Path,
    harness_c: Path,
    workdir: Path,
    jobs: int,
    timeout: int,
) -> str:
    obj_dir = workdir / "gcc-objs"
    obj_dir.mkdir(parents=True, exist_ok=True)
    tasks = []
    objs = []
    for i, src in enumerate(srcs):
        obj = obj_dir / f"{i:03d}_{src.stem}.o"
        objs.append(obj)
        tasks.append((gcc_bin, stub_dir, src, obj))

    with ThreadPoolExecutor(max_workers=jobs) as ex:
        for src, rc, err in ex.map(compile_gcc_obj, tasks):
            if rc != 0:
                raise RuntimeError(f"GCC compile failed on {src}: {err}")

    lib = workdir / "libbearssl_gcc.a"
    subprocess.run(["ar", "rcs", str(lib), *[str(o) for o in objs]], check=True, timeout=timeout)
    exe = workdir / "bearssl_smoke_gcc"
    subprocess.run(
        [gcc_bin, "-std=gnu11", "-O2", f"-I{BEARSSL_DIR}", str(harness_c), str(lib), "-o", str(exe)],
        check=True,
        timeout=timeout,
    )
    res = subprocess.run([str(exe)], capture_output=True, text=True, timeout=timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"GCC reference harness failed (rc={res.returncode}): {res.stderr}")
    return res.stdout


def build_and_run_zerocc(
    zerocc: Path,
    srcs: list[Path],
    stub_dir: Path,
    harness_c: Path,
    workdir: Path,
    level: int,
    jobs: int,
    timeout: int,
) -> str:
    print(f"\n=== BearSSL smoke (-O{level}, {len(srcs)} TUs) ===")
    obj_dir = workdir / f"zc-o{level}-objs"
    obj_dir.mkdir(parents=True, exist_ok=True)
    tasks = []
    objs = []
    for i, src in enumerate(srcs):
        obj = obj_dir / f"{i:03d}_{src.stem}.o"
        objs.append(obj)
        tasks.append((zerocc, stub_dir, src, level, obj))

    with ThreadPoolExecutor(max_workers=jobs) as ex:
        for src, rc, err in ex.map(compile_zerocc_obj, tasks):
            if rc != 0:
                raise RuntimeError(f"zerocc -O{level} compile failed on {src}:\n{err}")

    lib = workdir / f"libbearssl_o{level}.a"
    res = subprocess.run(
        [str(zerocc), "--ar", "rcs", str(lib), *[str(o) for o in objs]],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(f"zerocc --ar failed at -O{level}: {res.stderr}")

    exe = workdir / f"bearssl_smoke_o{level}"
    res = subprocess.run(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-O{level}",
            f"-I{BEARSSL_DIR}",
            str(harness_c),
            str(lib),
            "-o",
            str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(f"zerocc -O{level} link failed:\n{res.stderr}")

    res = subprocess.run([str(exe)], capture_output=True, text=True, timeout=timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(
            f"BearSSL harness failed at -O{level} (rc={res.returncode}):\n{res.stderr}"
        )
    if "BEARSSL_SMOKE_OK" not in res.stdout:
        raise RuntimeError(f"Missing BEARSSL_SMOKE_OK at -O{level}:\n{res.stdout}")
    return res.stdout


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_upstream_tarball(cache_dir: Path) -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"bearssl-{BEARSSL_UPSTREAM_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == BEARSSL_UPSTREAM_SHA256:
        return tarball
    print(f"Downloading BearSSL {BEARSSL_UPSTREAM_VERSION} from {BEARSSL_UPSTREAM_URL} ...")
    urllib.request.urlretrieve(BEARSSL_UPSTREAM_URL, tarball)
    actual = sha256_file(tarball)
    if actual != BEARSSL_UPSTREAM_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {BEARSSL_UPSTREAM_SHA256}"
        )
    return tarball


def run_upstream_level(
    zerocc: Path,
    tarball: Path | None,
    upstream_src_dir: Path | None,
    workdir: Path,
    level: int,
    jobs: int,
    timeout: int,
    full_testcrypto: bool,
) -> None:
    print(f"\n=== Upstream BearSSL {BEARSSL_UPSTREAM_VERSION} (-O{level}) ===")
    level_dir = workdir / f"upstream-o{level}"
    if upstream_src_dir is not None:
        src_dir = level_dir / f"bearssl-{BEARSSL_UPSTREAM_VERSION}"
        shutil.copytree(upstream_src_dir, src_dir)
    else:
        assert tarball is not None
        with tarfile.open(tarball, "r:gz") as tf:
            tf.extractall(level_dir)
        src_dir = level_dir / f"bearssl-{BEARSSL_UPSTREAM_VERSION}"

    make_cmd = [
        "make",
        "-C",
        str(src_dir),
        f"-j{jobs}",
        f"CC={zerocc}",
        f"CFLAGS=--bundled-sysroot -O{level}",
        f"LD={zerocc}",
        "LDFLAGS=--bundled-sysroot",
        f"AR={zerocc} --ar",
        "build/testcrypto",
        "build/testx509",
    ]
    res = subprocess.run(make_cmd, capture_output=True, text=True, timeout=timeout * 3, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"Upstream BearSSL build failed at -O{level}:\n{res.stderr}\n{res.stdout}")

    build_dir = src_dir / "build"
    res = subprocess.run([str(build_dir / "testx509")], cwd=str(build_dir), capture_output=True, text=True, timeout=timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"Upstream testx509 failed at -O{level} (rc={res.returncode}):\n{res.stderr}")

    suites = ["all"] if full_testcrypto else UPSTREAM_CRYPTO_SUITES
    tc_timeout = timeout * 4 if full_testcrypto else timeout
    res = subprocess.run([str(build_dir / "testcrypto"), *suites], cwd=str(build_dir), capture_output=True, text=True, timeout=tc_timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"Upstream testcrypto failed at -O{level} (rc={res.returncode}):\n{res.stderr}")
    print(f"PASS: Upstream BearSSL {BEARSSL_UPSTREAM_VERSION} testx509 + testcrypto (-O{level})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run vendored + upstream BearSSL x86-64 O0/O2/O3 smoke gate."
    )
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 2, 3])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--keep-build", action="store_true")
    parser.add_argument("--no-gcc-diff", action="store_true")
    parser.add_argument("--upstream-source-dir", type=Path, default=None)
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=ROOT / "build" / "cache" / f"bearssl-{BEARSSL_UPSTREAM_VERSION}",
    )
    parser.add_argument("--skip-vendored", action="store_true")
    parser.add_argument("--skip-upstream", action="store_true")
    parser.add_argument("--full-testcrypto", action="store_true")
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    sysroot = ROOT / "build" / "sysroot" / "x86_64"
    if not zerocc.is_file():
        print(f"ERROR: missing compiler binary: {zerocc}", file=sys.stderr)
        return 1
    if not sysroot.is_dir():
        print(f"ERROR: missing bundled sysroot: {sysroot}", file=sys.stderr)
        return 1
    if not BEARSSL_DIR.is_dir():
        print(f"ERROR: missing vendored BearSSL dir: {BEARSSL_DIR}", file=sys.stderr)
        return 1

    srcs = sorted(BEARSSL_DIR.rglob("*.c"))
    workdir = Path(tempfile.mkdtemp(prefix="zerocc-bearssl-smoke-"))
    try:
        stub_dir = workdir / "stub"
        (stub_dir / "zero_core" / "memory").mkdir(parents=True, exist_ok=True)
        (stub_dir / "zero_core" / "memory" / "zero_allocator.h").write_text(
            "#ifndef ZERO_ALLOCATOR_STUB_H\n"
            "#define ZERO_ALLOCATOR_STUB_H\n"
            "#include <stdint.h>\n"
            "static inline uint64_t zero_clock_get_cycles(void) {\n"
            "    return 0x123456789abcdef0ULL;\n"
            "}\n"
            "#endif\n",
            encoding="utf-8",
        )

        harness_c = workdir / "bearssl_smoke_harness.c"
        harness_c.write_text(HARNESS_C, encoding="utf-8")

        if not args.skip_vendored:
            gcc_out = None
            if not args.no_gcc_diff:
                gcc_bin = shutil.which("gcc-15") or shutil.which("gcc") or "cc"
                gcc_out = build_and_run_gcc(
                    gcc_bin, srcs, stub_dir, harness_c, workdir, args.jobs, args.timeout
                )

            for lvl in args.levels:
                zc_out = build_and_run_zerocc(
                    zerocc, srcs, stub_dir, harness_c, workdir, lvl, args.jobs, args.timeout
                )
                if gcc_out is not None and zc_out != gcc_out:
                    raise RuntimeError(
                        f"BearSSL -O{lvl} stdout differs from GCC reference!\n"
                        f"--- GCC ---\n{gcc_out}\n--- ZEROCC -O{lvl} ---\n{zc_out}"
                    )
                print(f"PASS: BearSSL ({len(srcs)} TUs, -O{lvl})")

        if not args.skip_upstream:
            tarball = None
            if args.upstream_source_dir is None:
                tarball = ensure_upstream_tarball(args.cache_dir)
            elif not args.upstream_source_dir.is_dir():
                print(f"ERROR: --upstream-source-dir not found: {args.upstream_source_dir}", file=sys.stderr)
                return 1
            for lvl in args.levels:
                run_upstream_level(
                    zerocc=zerocc,
                    tarball=tarball,
                    upstream_src_dir=args.upstream_source_dir,
                    workdir=workdir,
                    level=lvl,
                    jobs=args.jobs,
                    timeout=args.timeout,
                    full_testcrypto=args.full_testcrypto,
                )
    finally:
        if args.keep_build:
            print(f"Kept workdir: {workdir}")
        else:
            shutil.rmtree(workdir, ignore_errors=True)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
