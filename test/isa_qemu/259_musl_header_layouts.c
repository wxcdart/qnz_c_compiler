/* Sprint 1504: record layouts from the built-in headers match musl, so records
 * holding them and libc calls filling them agree with GCC. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/ioctl.h>

#define SHOW(t) printf("%d/%d ", (int)sizeof(t), (int)_Alignof(t))

static atomic_flag flag = ATOMIC_FLAG_INIT;

int main(void) {
    SHOW(struct winsize); SHOW(struct sigevent);
    SHOW(struct file_handle); SHOW(struct f_owner_ex); SHOW(atomic_flag);
    SHOW(struct sched_param); SHOW(jmp_buf); SHOW(sigjmp_buf);
    SHOW(pthread_cond_t); SHOW(cpu_set_t);
    printf("\n%d %d\n",
           (int)offsetof(struct sigevent, sigev_notify),
           (int)offsetof(struct sigevent, sigev_notify_attributes));
    int a = atomic_flag_test_and_set(&flag);
    int b = atomic_flag_test_and_set(&flag);
    atomic_flag_clear(&flag);
    int c = atomic_flag_test_and_set(&flag);
    printf("%d %d %d\n", a, b, c);
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(1, &set);
    CPU_SET(70, &set);
    printf("%d %d %d\n", !!CPU_ISSET(1, &set), !!CPU_ISSET(2, &set), !!CPU_ISSET(70, &set));
    return 0;
}
