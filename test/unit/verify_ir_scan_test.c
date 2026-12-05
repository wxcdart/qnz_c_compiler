/* verify_ir_scan.py gate behavior: a compile that fails without an
 * ir-verify finding (crash, error, timeout) must fail the gate, and a
 * clean directory must pass it.  Uses --glob so the fixture is small. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void) {
    printf("Testing verify_ir_scan gate...\n");

    if (access("build/bin/zerocc", X_OK) != 0) {
        printf("  SKIP: build/bin/zerocc not found\n");
        return 0;
    }

    char dir[128];
    snprintf(dir, sizeof dir, "/tmp/zc_viscan_%d", (int)getpid());
    if (mkdir(dir, 0755) != 0) {
        printf("  SKIP: cannot create %s\n", dir);
        return 0;
    }

    char path[192];
    snprintf(path, sizeof path, "%s/good.c", dir);
    FILE *f = fopen(path, "w");
    if (!f) { printf("  SKIP: cannot write fixture\n"); return 0; }
    fputs("int main(void) { return 0; }\n", f);
    fclose(f);
    snprintf(path, sizeof path, "%s/bad.c", dir);
    f = fopen(path, "w");
    if (!f) { printf("  SKIP: cannot write fixture\n"); return 0; }
    fputs("int main( { broken\n", f);
    fclose(f);

    char cmd[512];
    snprintf(cmd, sizeof cmd,
             "python3 tools/verify/verify_ir_scan.py --glob '%s/*.c' > '%s/out.txt' 2>&1",
             dir, dir);
    int rc = system(cmd);
    if (!WIFEXITED(rc) || WEXITSTATUS(rc) != 1) {
        printf("  FAIL: scan with a failing compile must exit 1 (system rc=%d)\n", rc);
        return 1;
    }
    snprintf(path, sizeof path, "%s/out.txt", dir);
    f = fopen(path, "r");
    char out[4096] = {0};
    if (f) { size_t r = fread(out, 1, sizeof out - 1, f); (void)r; fclose(f); }
    if (!strstr(out, "compile failed") || !strstr(out, "bad.c")) {
        printf("  FAIL: scan output must name the failing compile, got:\n%s\n", out);
        return 1;
    }
    printf("  ok failing compile fails the gate\n");

    snprintf(path, sizeof path, "%s/bad.c", dir);
    remove(path);
    rc = system(cmd);
    if (!WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
        printf("  FAIL: clean directory must pass the gate (system rc=%d)\n", rc);
        return 1;
    }
    printf("  ok clean directory passes\n");

    snprintf(path, sizeof path, "%s/good.c", dir);
    remove(path);
    snprintf(path, sizeof path, "%s/out.txt", dir);
    remove(path);
    rmdir(dir);

    printf("All verify_ir_scan gate tests passed!\n");
    return 0;
}
