/* Sprint 1511: constants the built-in headers gained must have musl's values. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <threads.h>
#include <unistd.h>
#include <stdatomic.h>
#include <stdio.h>

#define P(x) printf(#x " %lld\n", (long long)(x))

int main(void) {
#ifdef DT_BLK
    P(DT_BLK);
#endif
#ifdef DT_CHR
    P(DT_CHR);
#endif
#ifdef DT_DIR
    P(DT_DIR);
#endif
#ifdef DT_FIFO
    P(DT_FIFO);
#endif
#ifdef DT_LNK
    P(DT_LNK);
#endif
#ifdef DT_REG
    P(DT_REG);
#endif
#ifdef DT_SOCK
    P(DT_SOCK);
#endif
#ifdef DT_UNKNOWN
    P(DT_UNKNOWN);
#endif
#ifdef DT_WHT
    P(DT_WHT);
#endif
#ifdef RTLD_DI_LINKMAP
    P(RTLD_DI_LINKMAP);
#endif
#ifdef RTLD_NODELETE
    P(RTLD_NODELETE);
#endif
#ifdef RTLD_NOLOAD
    P(RTLD_NOLOAD);
#endif
#ifdef AT_EMPTY_PATH
    P(AT_EMPTY_PATH);
#endif
#ifdef AT_NO_AUTOMOUNT
    P(AT_NO_AUTOMOUNT);
#endif
#ifdef AT_RECURSIVE
    P(AT_RECURSIVE);
#endif
#ifdef AT_STATX_DONT_SYNC
    P(AT_STATX_DONT_SYNC);
#endif
#ifdef AT_STATX_FORCE_SYNC
    P(AT_STATX_FORCE_SYNC);
#endif
#ifdef AT_STATX_SYNC_AS_STAT
    P(AT_STATX_SYNC_AS_STAT);
#endif
#ifdef AT_STATX_SYNC_TYPE
    P(AT_STATX_SYNC_TYPE);
#endif
#ifdef DN_ACCESS
    P(DN_ACCESS);
#endif
#ifdef DN_ATTRIB
    P(DN_ATTRIB);
#endif
#ifdef DN_CREATE
    P(DN_CREATE);
#endif
#ifdef DN_DELETE
    P(DN_DELETE);
#endif
#ifdef DN_MODIFY
    P(DN_MODIFY);
#endif
#ifdef DN_MULTISHOT
    P(DN_MULTISHOT);
#endif
#ifdef DN_RENAME
    P(DN_RENAME);
#endif
#ifdef FALLOC_FL_KEEP_SIZE
    P(FALLOC_FL_KEEP_SIZE);
#endif
#ifdef FALLOC_FL_PUNCH_HOLE
    P(FALLOC_FL_PUNCH_HOLE);
#endif
#ifdef FAPPEND
    P(FAPPEND);
#endif
#ifdef FASYNC
    P(FASYNC);
#endif
#ifdef FD_CLOEXEC
    P(FD_CLOEXEC);
#endif
#ifdef FFSYNC
    P(FFSYNC);
#endif
#ifdef FNDELAY
    P(FNDELAY);
#endif
#ifdef FNONBLOCK
    P(FNONBLOCK);
#endif
#ifdef F_ADD_SEALS
    P(F_ADD_SEALS);
#endif
#ifdef F_CANCELLK
    P(F_CANCELLK);
#endif
#ifdef F_DUPFD
    P(F_DUPFD);
#endif
#ifdef F_DUPFD_CLOEXEC
    P(F_DUPFD_CLOEXEC);
#endif
#ifdef F_GETFD
    P(F_GETFD);
#endif
#ifdef F_GETFL
    P(F_GETFL);
#endif
#ifdef F_GETLEASE
    P(F_GETLEASE);
#endif
#ifdef F_GETOWN
    P(F_GETOWN);
#endif
#ifdef F_GETOWNER_UIDS
    P(F_GETOWNER_UIDS);
#endif
#ifdef F_GETOWN_EX
    P(F_GETOWN_EX);
#endif
#ifdef F_GETPIPE_SZ
    P(F_GETPIPE_SZ);
#endif
#ifdef F_GETSIG
    P(F_GETSIG);
#endif
#ifdef F_GET_FILE_RW_HINT
    P(F_GET_FILE_RW_HINT);
#endif
#ifdef F_GET_RW_HINT
    P(F_GET_RW_HINT);
#endif
#ifdef F_GET_SEALS
    P(F_GET_SEALS);
#endif
#ifdef F_NOTIFY
    P(F_NOTIFY);
#endif
#ifdef F_OFD_GETLK
    P(F_OFD_GETLK);
#endif
#ifdef F_OFD_SETLK
    P(F_OFD_SETLK);
#endif
#ifdef F_OFD_SETLKW
    P(F_OFD_SETLKW);
#endif
#ifdef F_OK
    P(F_OK);
#endif
#ifdef F_OWNER_GID
    P(F_OWNER_GID);
#endif
#ifdef F_OWNER_PGRP
    P(F_OWNER_PGRP);
#endif
#ifdef F_OWNER_PID
    P(F_OWNER_PID);
#endif
#ifdef F_OWNER_TID
    P(F_OWNER_TID);
#endif
#ifdef F_SEAL_FUTURE_WRITE
    P(F_SEAL_FUTURE_WRITE);
#endif
#ifdef F_SEAL_GROW
    P(F_SEAL_GROW);
#endif
#ifdef F_SEAL_SEAL
    P(F_SEAL_SEAL);
#endif
#ifdef F_SEAL_SHRINK
    P(F_SEAL_SHRINK);
#endif
#ifdef F_SEAL_WRITE
    P(F_SEAL_WRITE);
#endif
#ifdef F_SETFD
    P(F_SETFD);
#endif
#ifdef F_SETFL
    P(F_SETFL);
#endif
#ifdef F_SETLEASE
    P(F_SETLEASE);
#endif
#ifdef F_SETOWN
    P(F_SETOWN);
#endif
#ifdef F_SETOWN_EX
    P(F_SETOWN_EX);
#endif
#ifdef F_SETPIPE_SZ
    P(F_SETPIPE_SZ);
#endif
#ifdef F_SETSIG
    P(F_SETSIG);
#endif
#ifdef F_SET_FILE_RW_HINT
    P(F_SET_FILE_RW_HINT);
#endif
#ifdef F_SET_RW_HINT
    P(F_SET_RW_HINT);
#endif
#ifdef MAX_HANDLE_SZ
    P(MAX_HANDLE_SZ);
#endif
#ifdef O_ACCMODE
    P(O_ACCMODE);
#endif
#ifdef O_ASYNC
    P(O_ASYNC);
#endif
#ifdef O_CLOEXEC
    P(O_CLOEXEC);
#endif
#ifdef O_DIRECT
    P(O_DIRECT);
#endif
#ifdef O_DIRECTORY
    P(O_DIRECTORY);
#endif
#ifdef O_DSYNC
    P(O_DSYNC);
#endif
#ifdef O_EXEC
    P(O_EXEC);
#endif
#ifdef O_LARGEFILE
    P(O_LARGEFILE);
#endif
#ifdef O_NDELAY
    P(O_NDELAY);
#endif
#ifdef O_NOATIME
    P(O_NOATIME);
#endif
#ifdef O_NOCTTY
    P(O_NOCTTY);
#endif
#ifdef O_NOFOLLOW
    P(O_NOFOLLOW);
#endif
#ifdef O_PATH
    P(O_PATH);
#endif
#ifdef O_RSYNC
    P(O_RSYNC);
#endif
#ifdef O_SEARCH
    P(O_SEARCH);
#endif
#ifdef O_SYNC
    P(O_SYNC);
#endif
#ifdef O_TMPFILE
    P(O_TMPFILE);
#endif
#ifdef O_TTY_INIT
    P(O_TTY_INIT);
#endif
#ifdef RWF_WRITE_LIFE_NOT_SET
    P(RWF_WRITE_LIFE_NOT_SET);
#endif
#ifdef RWH_WRITE_LIFE_EXTREME
    P(RWH_WRITE_LIFE_EXTREME);
#endif
#ifdef RWH_WRITE_LIFE_LONG
    P(RWH_WRITE_LIFE_LONG);
#endif
#ifdef RWH_WRITE_LIFE_MEDIUM
    P(RWH_WRITE_LIFE_MEDIUM);
#endif
#ifdef RWH_WRITE_LIFE_NONE
    P(RWH_WRITE_LIFE_NONE);
#endif
#ifdef RWH_WRITE_LIFE_SHORT
    P(RWH_WRITE_LIFE_SHORT);
#endif
#ifdef R_OK
    P(R_OK);
#endif
#ifdef SEEK_CUR
    P(SEEK_CUR);
#endif
#ifdef SEEK_END
    P(SEEK_END);
#endif
#ifdef SEEK_SET
    P(SEEK_SET);
#endif
#ifdef SPLICE_F_GIFT
    P(SPLICE_F_GIFT);
#endif
#ifdef SPLICE_F_MORE
    P(SPLICE_F_MORE);
#endif
#ifdef SPLICE_F_MOVE
    P(SPLICE_F_MOVE);
#endif
#ifdef SPLICE_F_NONBLOCK
    P(SPLICE_F_NONBLOCK);
#endif
#ifdef SYNC_FILE_RANGE_WAIT_AFTER
    P(SYNC_FILE_RANGE_WAIT_AFTER);
#endif
#ifdef SYNC_FILE_RANGE_WAIT_BEFORE
    P(SYNC_FILE_RANGE_WAIT_BEFORE);
#endif
#ifdef SYNC_FILE_RANGE_WRITE
    P(SYNC_FILE_RANGE_WRITE);
#endif
#ifdef S_IRGRP
    P(S_IRGRP);
#endif
#ifdef S_IROTH
    P(S_IROTH);
#endif
#ifdef S_IRUSR
    P(S_IRUSR);
#endif
#ifdef S_IRWXG
    P(S_IRWXG);
#endif
#ifdef S_IRWXO
    P(S_IRWXO);
#endif
#ifdef S_IRWXU
    P(S_IRWXU);
#endif
#ifdef S_ISGID
    P(S_ISGID);
#endif
#ifdef S_ISUID
    P(S_ISUID);
#endif
#ifdef S_ISVTX
    P(S_ISVTX);
#endif
#ifdef S_IWGRP
    P(S_IWGRP);
#endif
#ifdef S_IWOTH
    P(S_IWOTH);
#endif
#ifdef S_IWUSR
    P(S_IWUSR);
#endif
#ifdef S_IXGRP
    P(S_IXGRP);
#endif
#ifdef S_IXOTH
    P(S_IXOTH);
#endif
#ifdef S_IXUSR
    P(S_IXUSR);
#endif
#ifdef W_OK
    P(W_OK);
#endif
#ifdef X_OK
    P(X_OK);
#endif
#ifdef DBL_DECIMAL_DIG
    P(DBL_DECIMAL_DIG);
#endif
#ifdef DBL_HAS_SUBNORM
    P(DBL_HAS_SUBNORM);
#endif
#ifdef DECIMAL_DIG
    P(DECIMAL_DIG);
#endif
#ifdef FLT_DECIMAL_DIG
    P(FLT_DECIMAL_DIG);
#endif
#ifdef FLT_EVAL_METHOD
    P(FLT_EVAL_METHOD);
#endif
#ifdef FLT_HAS_SUBNORM
    P(FLT_HAS_SUBNORM);
#endif
#ifdef LDBL_DECIMAL_DIG
    P(LDBL_DECIMAL_DIG);
#endif
#ifdef LDBL_HAS_SUBNORM
    P(LDBL_HAS_SUBNORM);
#endif
#ifdef SIG_ATOMIC_MAX
    P(SIG_ATOMIC_MAX);
#endif
#ifdef SIG_ATOMIC_MIN
    P(SIG_ATOMIC_MIN);
#endif
#ifdef WCHAR_MAX
    P(WCHAR_MAX);
#endif
#ifdef WCHAR_MIN
    P(WCHAR_MIN);
#endif
#ifdef WINT_MAX
    P(WINT_MAX);
#endif
#ifdef WINT_MIN
    P(WINT_MIN);
#endif
#ifdef ARG_MAX
    P(ARG_MAX);
#endif
#ifdef BC_BASE_MAX
    P(BC_BASE_MAX);
#endif
#ifdef BC_DIM_MAX
    P(BC_DIM_MAX);
#endif
#ifdef BC_SCALE_MAX
    P(BC_SCALE_MAX);
#endif
#ifdef BC_STRING_MAX
    P(BC_STRING_MAX);
#endif
#ifdef CHARCLASS_NAME_MAX
    P(CHARCLASS_NAME_MAX);
#endif
#ifdef COLL_WEIGHTS_MAX
    P(COLL_WEIGHTS_MAX);
#endif
#ifdef DELAYTIMER_MAX
    P(DELAYTIMER_MAX);
#endif
#ifdef EXPR_NEST_MAX
    P(EXPR_NEST_MAX);
#endif
#ifdef FILESIZEBITS
    P(FILESIZEBITS);
#endif
#ifdef HOST_NAME_MAX
    P(HOST_NAME_MAX);
#endif
#ifdef IOV_MAX
    P(IOV_MAX);
#endif
#ifdef LINE_MAX
    P(LINE_MAX);
#endif
#ifdef LOGIN_NAME_MAX
    P(LOGIN_NAME_MAX);
#endif
#ifdef LONG_BIT
    P(LONG_BIT);
#endif
#ifdef MB_LEN_MAX
    P(MB_LEN_MAX);
#endif
#ifdef MQ_PRIO_MAX
    P(MQ_PRIO_MAX);
#endif
#ifdef NGROUPS_MAX
    P(NGROUPS_MAX);
#endif
#ifdef NL_ARGMAX
    P(NL_ARGMAX);
#endif
#ifdef NL_LANGMAX
    P(NL_LANGMAX);
#endif
#ifdef NL_MSGMAX
    P(NL_MSGMAX);
#endif
#ifdef NL_NMAX
    P(NL_NMAX);
#endif
#ifdef NL_SETMAX
    P(NL_SETMAX);
#endif
#ifdef NL_TEXTMAX
    P(NL_TEXTMAX);
#endif
#ifdef NZERO
    P(NZERO);
#endif
#ifdef PAGESIZE
    P(PAGESIZE);
#endif
#ifdef PAGE_SIZE
    P(PAGE_SIZE);
#endif
#ifdef PIPE_BUF
    P(PIPE_BUF);
#endif
#ifdef PTHREAD_DESTRUCTOR_ITERATIONS
    P(PTHREAD_DESTRUCTOR_ITERATIONS);
#endif
#ifdef PTHREAD_KEYS_MAX
    P(PTHREAD_KEYS_MAX);
#endif
#ifdef PTHREAD_STACK_MIN
    P(PTHREAD_STACK_MIN);
#endif
#ifdef RE_DUP_MAX
    P(RE_DUP_MAX);
#endif
#ifdef SEM_NSEMS_MAX
    P(SEM_NSEMS_MAX);
#endif
#ifdef SEM_VALUE_MAX
    P(SEM_VALUE_MAX);
#endif
#ifdef SYMLOOP_MAX
    P(SYMLOOP_MAX);
#endif
#ifdef TTY_NAME_MAX
    P(TTY_NAME_MAX);
#endif
#ifdef TZNAME_MAX
    P(TZNAME_MAX);
#endif
#ifdef WORD_BIT
    P(WORD_BIT);
#endif
#ifdef FP_FAST_FMA
    P(FP_FAST_FMA);
#endif
#ifdef FP_FAST_FMAF
    P(FP_FAST_FMAF);
#endif
#ifdef FP_ILOGB0
    P(FP_ILOGB0);
#endif
#ifdef FP_ILOGBNAN
    P(FP_ILOGBNAN);
#endif
#ifdef MATH_ERREXCEPT
    P(MATH_ERREXCEPT);
#endif
#ifdef MATH_ERRNO
    P(MATH_ERRNO);
#endif
#ifdef math_errhandling
    P(math_errhandling);
#endif
#ifdef CLOCKS_PER_SEC
    P(CLOCKS_PER_SEC);
#endif
#ifdef CLOCK_BOOTTIME
    P(CLOCK_BOOTTIME);
#endif
#ifdef CLOCK_BOOTTIME_ALARM
    P(CLOCK_BOOTTIME_ALARM);
#endif
#ifdef CLOCK_MONOTONIC
    P(CLOCK_MONOTONIC);
#endif
#ifdef CLOCK_MONOTONIC_COARSE
    P(CLOCK_MONOTONIC_COARSE);
#endif
#ifdef CLOCK_MONOTONIC_RAW
    P(CLOCK_MONOTONIC_RAW);
#endif
#ifdef CLOCK_PROCESS_CPUTIME_ID
    P(CLOCK_PROCESS_CPUTIME_ID);
#endif
#ifdef CLOCK_REALTIME
    P(CLOCK_REALTIME);
#endif
#ifdef CLOCK_REALTIME_ALARM
    P(CLOCK_REALTIME_ALARM);
#endif
#ifdef CLOCK_REALTIME_COARSE
    P(CLOCK_REALTIME_COARSE);
#endif
#ifdef CLOCK_SGI_CYCLE
    P(CLOCK_SGI_CYCLE);
#endif
#ifdef CLOCK_TAI
    P(CLOCK_TAI);
#endif
#ifdef CLOCK_THREAD_CPUTIME_ID
    P(CLOCK_THREAD_CPUTIME_ID);
#endif
#ifdef CLONE_CHILD_CLEARTID
    P(CLONE_CHILD_CLEARTID);
#endif
#ifdef CLONE_CHILD_SETTID
    P(CLONE_CHILD_SETTID);
#endif
#ifdef CLONE_DETACHED
    P(CLONE_DETACHED);
#endif
#ifdef CLONE_FILES
    P(CLONE_FILES);
#endif
#ifdef CLONE_FS
    P(CLONE_FS);
#endif
#ifdef CLONE_IO
    P(CLONE_IO);
#endif
#ifdef CLONE_NEWCGROUP
    P(CLONE_NEWCGROUP);
#endif
#ifdef CLONE_NEWIPC
    P(CLONE_NEWIPC);
#endif
#ifdef CLONE_NEWNET
    P(CLONE_NEWNET);
#endif
#ifdef CLONE_NEWNS
    P(CLONE_NEWNS);
#endif
#ifdef CLONE_NEWPID
    P(CLONE_NEWPID);
#endif
#ifdef CLONE_NEWTIME
    P(CLONE_NEWTIME);
#endif
#ifdef CLONE_NEWUSER
    P(CLONE_NEWUSER);
#endif
#ifdef CLONE_NEWUTS
    P(CLONE_NEWUTS);
#endif
#ifdef CLONE_PARENT
    P(CLONE_PARENT);
#endif
#ifdef CLONE_PARENT_SETTID
    P(CLONE_PARENT_SETTID);
#endif
#ifdef CLONE_PIDFD
    P(CLONE_PIDFD);
#endif
#ifdef CLONE_PTRACE
    P(CLONE_PTRACE);
#endif
#ifdef CLONE_SETTLS
    P(CLONE_SETTLS);
#endif
#ifdef CLONE_SIGHAND
    P(CLONE_SIGHAND);
#endif
#ifdef CLONE_SYSVSEM
    P(CLONE_SYSVSEM);
#endif
#ifdef CLONE_THREAD
    P(CLONE_THREAD);
#endif
#ifdef CLONE_UNTRACED
    P(CLONE_UNTRACED);
#endif
#ifdef CLONE_VFORK
    P(CLONE_VFORK);
#endif
#ifdef CLONE_VM
    P(CLONE_VM);
#endif
#ifdef CPU_SETSIZE
    P(CPU_SETSIZE);
#endif
#ifdef CSIGNAL
    P(CSIGNAL);
#endif
#ifdef SCHED_BATCH
    P(SCHED_BATCH);
#endif
#ifdef SCHED_DEADLINE
    P(SCHED_DEADLINE);
#endif
#ifdef SCHED_FIFO
    P(SCHED_FIFO);
#endif
#ifdef SCHED_IDLE
    P(SCHED_IDLE);
#endif
#ifdef SCHED_OTHER
    P(SCHED_OTHER);
#endif
#ifdef SCHED_RESET_ON_FORK
    P(SCHED_RESET_ON_FORK);
#endif
#ifdef SCHED_RR
    P(SCHED_RR);
#endif
#ifdef TIMER_ABSTIME
    P(TIMER_ABSTIME);
#endif
#ifdef TIME_UTC
    P(TIME_UTC);
#endif
#ifdef BUS_ADRALN
    P(BUS_ADRALN);
#endif
#ifdef BUS_ADRERR
    P(BUS_ADRERR);
#endif
#ifdef BUS_MCEERR_AO
    P(BUS_MCEERR_AO);
#endif
#ifdef BUS_MCEERR_AR
    P(BUS_MCEERR_AR);
#endif
#ifdef BUS_OBJERR
    P(BUS_OBJERR);
#endif
#ifdef CLD_CONTINUED
    P(CLD_CONTINUED);
#endif
#ifdef CLD_DUMPED
    P(CLD_DUMPED);
#endif
#ifdef CLD_EXITED
    P(CLD_EXITED);
#endif
#ifdef CLD_KILLED
    P(CLD_KILLED);
#endif
#ifdef CLD_STOPPED
    P(CLD_STOPPED);
#endif
#ifdef CLD_TRAPPED
    P(CLD_TRAPPED);
#endif
#ifdef ESR_MAGIC
    P(ESR_MAGIC);
#endif
#ifdef EXTRA_MAGIC
    P(EXTRA_MAGIC);
#endif
#ifdef FPE_FLTDIV
    P(FPE_FLTDIV);
#endif
#ifdef FPE_FLTINV
    P(FPE_FLTINV);
#endif
#ifdef FPE_FLTOVF
    P(FPE_FLTOVF);
#endif
#ifdef FPE_FLTRES
    P(FPE_FLTRES);
#endif
#ifdef FPE_FLTSUB
    P(FPE_FLTSUB);
#endif
#ifdef FPE_FLTUND
    P(FPE_FLTUND);
#endif
#ifdef FPE_INTDIV
    P(FPE_INTDIV);
#endif
#ifdef FPE_INTOVF
    P(FPE_INTOVF);
#endif
#ifdef FPSIMD_MAGIC
    P(FPSIMD_MAGIC);
#endif
#ifdef ILL_BADSTK
    P(ILL_BADSTK);
#endif
#ifdef ILL_COPROC
    P(ILL_COPROC);
#endif
#ifdef ILL_ILLADR
    P(ILL_ILLADR);
#endif
#ifdef ILL_ILLOPC
    P(ILL_ILLOPC);
#endif
#ifdef ILL_ILLOPN
    P(ILL_ILLOPN);
#endif
#ifdef ILL_ILLTRP
    P(ILL_ILLTRP);
#endif
#ifdef ILL_PRVOPC
    P(ILL_PRVOPC);
#endif
#ifdef ILL_PRVREG
    P(ILL_PRVREG);
#endif
#ifdef POLL_ERR
    P(POLL_ERR);
#endif
#ifdef POLL_HUP
    P(POLL_HUP);
#endif
#ifdef POLL_IN
    P(POLL_IN);
#endif
#ifdef POLL_MSG
    P(POLL_MSG);
#endif
#ifdef POLL_OUT
    P(POLL_OUT);
#endif
#ifdef POLL_PRI
    P(POLL_PRI);
#endif
#ifdef REG_A0
    P(REG_A0);
#endif
#ifdef REG_PC
    P(REG_PC);
#endif
#ifdef REG_RA
    P(REG_RA);
#endif
#ifdef REG_S0
    P(REG_S0);
#endif
#ifdef REG_S1
    P(REG_S1);
#endif
#ifdef REG_S2
    P(REG_S2);
#endif
#ifdef REG_SP
    P(REG_SP);
#endif
#ifdef REG_TP
    P(REG_TP);
#endif
#ifdef SA_EXPOSE_TAGBITS
    P(SA_EXPOSE_TAGBITS);
#endif
#ifdef SA_UNSUPPORTED
    P(SA_UNSUPPORTED);
#endif
#ifdef SEGV_ACCERR
    P(SEGV_ACCERR);
#endif
#ifdef SEGV_BNDERR
    P(SEGV_BNDERR);
#endif
#ifdef SEGV_MAPERR
    P(SEGV_MAPERR);
#endif
#ifdef SEGV_MTEAERR
    P(SEGV_MTEAERR);
#endif
#ifdef SEGV_MTESERR
    P(SEGV_MTESERR);
#endif
#ifdef SEGV_PKUERR
    P(SEGV_PKUERR);
#endif
#ifdef SIGEV_NONE
    P(SIGEV_NONE);
#endif
#ifdef SIGEV_SIGNAL
    P(SIGEV_SIGNAL);
#endif
#ifdef SIGEV_THREAD
    P(SIGEV_THREAD);
#endif
#ifdef SIGEV_THREAD_ID
    P(SIGEV_THREAD_ID);
#endif
#ifdef SS_FLAG_BITS
    P(SS_FLAG_BITS);
#endif
#ifdef SVE_MAGIC
    P(SVE_MAGIC);
#endif
#ifdef SVE_NUM_PREGS
    P(SVE_NUM_PREGS);
#endif
#ifdef SVE_NUM_ZREGS
    P(SVE_NUM_ZREGS);
#endif
#ifdef SVE_VL_MAX
    P(SVE_VL_MAX);
#endif
#ifdef SVE_VL_MIN
    P(SVE_VL_MIN);
#endif
#ifdef SVE_VQ_BYTES
    P(SVE_VQ_BYTES);
#endif
#ifdef SVE_VQ_MAX
    P(SVE_VQ_MAX);
#endif
#ifdef SVE_VQ_MIN
    P(SVE_VQ_MIN);
#endif
#ifdef SYS_SECCOMP
    P(SYS_SECCOMP);
#endif
#ifdef SYS_USER_DISPATCH
    P(SYS_USER_DISPATCH);
#endif
#ifdef TRAP_BRANCH
    P(TRAP_BRANCH);
#endif
#ifdef TRAP_BRKPT
    P(TRAP_BRKPT);
#endif
#ifdef TRAP_HWBKPT
    P(TRAP_HWBKPT);
#endif
#ifdef TRAP_TRACE
    P(TRAP_TRACE);
#endif
#ifdef TRAP_UNK
    P(TRAP_UNK);
#endif
#ifdef ATOMIC_BOOL_LOCK_FREE
    P(ATOMIC_BOOL_LOCK_FREE);
#endif
#ifdef ATOMIC_CHAR16_T_LOCK_FREE
    P(ATOMIC_CHAR16_T_LOCK_FREE);
#endif
#ifdef ATOMIC_CHAR32_T_LOCK_FREE
    P(ATOMIC_CHAR32_T_LOCK_FREE);
#endif
#ifdef ATOMIC_CHAR_LOCK_FREE
    P(ATOMIC_CHAR_LOCK_FREE);
#endif
#ifdef ATOMIC_INT_LOCK_FREE
    P(ATOMIC_INT_LOCK_FREE);
#endif
#ifdef ATOMIC_LLONG_LOCK_FREE
    P(ATOMIC_LLONG_LOCK_FREE);
#endif
#ifdef ATOMIC_LONG_LOCK_FREE
    P(ATOMIC_LONG_LOCK_FREE);
#endif
#ifdef ATOMIC_POINTER_LOCK_FREE
    P(ATOMIC_POINTER_LOCK_FREE);
#endif
#ifdef ATOMIC_SHORT_LOCK_FREE
    P(ATOMIC_SHORT_LOCK_FREE);
#endif
#ifdef ATOMIC_WCHAR_T_LOCK_FREE
    P(ATOMIC_WCHAR_T_LOCK_FREE);
#endif
#ifdef SIG_ATOMIC_MAX
    P(SIG_ATOMIC_MAX);
#endif
#ifdef SIG_ATOMIC_MIN
    P(SIG_ATOMIC_MIN);
#endif
#ifdef WCHAR_MAX
    P(WCHAR_MAX);
#endif
#ifdef WCHAR_MIN
    P(WCHAR_MIN);
#endif
#ifdef WINT_MAX
    P(WINT_MAX);
#endif
#ifdef WINT_MIN
    P(WINT_MIN);
#endif
#ifdef FOPEN_MAX
    P(FOPEN_MAX);
#endif
#ifdef RENAME_EXCHANGE
    P(RENAME_EXCHANGE);
#endif
#ifdef RENAME_NOREPLACE
    P(RENAME_NOREPLACE);
#endif
#ifdef RENAME_WHITEOUT
    P(RENAME_WHITEOUT);
#endif
#ifdef WNOHANG
    P(WNOHANG);
#endif
#ifdef WUNTRACED
    P(WUNTRACED);
#endif
#ifdef L_INCR
    P(L_INCR);
#endif
#ifdef L_SET
    P(L_SET);
#endif
#ifdef L_XTND
    P(L_XTND);
#endif
#ifdef FIOASYNC
    P(FIOASYNC);
#endif
#ifdef FIOCLEX
    P(FIOCLEX);
#endif
#ifdef FIOGETOWN
    P(FIOGETOWN);
#endif
#ifdef FIONBIO
    P(FIONBIO);
#endif
#ifdef FIONCLEX
    P(FIONCLEX);
#endif
#ifdef FIONREAD
    P(FIONREAD);
#endif
#ifdef FIOQSIZE
    P(FIOQSIZE);
#endif
#ifdef FIOSETOWN
    P(FIOSETOWN);
#endif
#ifdef N_6PACK
    P(N_6PACK);
#endif
#ifdef N_AX25
    P(N_AX25);
#endif
#ifdef N_CAIF
    P(N_CAIF);
#endif
#ifdef N_GIGASET_M101
    P(N_GIGASET_M101);
#endif
#ifdef N_GSM0710
    P(N_GSM0710);
#endif
#ifdef N_HCI
    P(N_HCI);
#endif
#ifdef N_HDLC
    P(N_HDLC);
#endif
#ifdef N_IRDA
    P(N_IRDA);
#endif
#ifdef N_MASC
    P(N_MASC);
#endif
#ifdef N_MOUSE
    P(N_MOUSE);
#endif
#ifdef N_NCI
    P(N_NCI);
#endif
#ifdef N_NULL
    P(N_NULL);
#endif
#ifdef N_PPP
    P(N_PPP);
#endif
#ifdef N_PPS
    P(N_PPS);
#endif
#ifdef N_PROFIBUS_FDL
    P(N_PROFIBUS_FDL);
#endif
#ifdef N_R3964
    P(N_R3964);
#endif
#ifdef N_SLCAN
    P(N_SLCAN);
#endif
#ifdef N_SLIP
    P(N_SLIP);
#endif
#ifdef N_SMSBLOCK
    P(N_SMSBLOCK);
#endif
#ifdef N_SPEAKUP
    P(N_SPEAKUP);
#endif
#ifdef N_STRIP
    P(N_STRIP);
#endif
#ifdef N_SYNC_PPP
    P(N_SYNC_PPP);
#endif
#ifdef N_TI_WL
    P(N_TI_WL);
#endif
#ifdef N_TRACEROUTER
    P(N_TRACEROUTER);
#endif
#ifdef N_TRACESINK
    P(N_TRACESINK);
#endif
#ifdef N_TTY
    P(N_TTY);
#endif
#ifdef N_V253
    P(N_V253);
#endif
#ifdef N_X25
    P(N_X25);
#endif
#ifdef SIOCADDDLCI
    P(SIOCADDDLCI);
#endif
#ifdef SIOCADDMULTI
    P(SIOCADDMULTI);
#endif
#ifdef SIOCADDRT
    P(SIOCADDRT);
#endif
#ifdef SIOCATMARK
    P(SIOCATMARK);
#endif
#ifdef SIOCDARP
    P(SIOCDARP);
#endif
#ifdef SIOCDELDLCI
    P(SIOCDELDLCI);
#endif
#ifdef SIOCDELMULTI
    P(SIOCDELMULTI);
#endif
#ifdef SIOCDELRT
    P(SIOCDELRT);
#endif
#ifdef SIOCDEVPRIVATE
    P(SIOCDEVPRIVATE);
#endif
#ifdef SIOCDIFADDR
    P(SIOCDIFADDR);
#endif
#ifdef SIOCDRARP
    P(SIOCDRARP);
#endif
#ifdef SIOCGARP
    P(SIOCGARP);
#endif
#ifdef SIOCGIFADDR
    P(SIOCGIFADDR);
#endif
#ifdef SIOCGIFBR
    P(SIOCGIFBR);
#endif
#ifdef SIOCGIFBRDADDR
    P(SIOCGIFBRDADDR);
#endif
#ifdef SIOCGIFCONF
    P(SIOCGIFCONF);
#endif
#ifdef SIOCGIFCOUNT
    P(SIOCGIFCOUNT);
#endif
#ifdef SIOCGIFDSTADDR
    P(SIOCGIFDSTADDR);
#endif
#ifdef SIOCGIFENCAP
    P(SIOCGIFENCAP);
#endif
#ifdef SIOCGIFFLAGS
    P(SIOCGIFFLAGS);
#endif
#ifdef SIOCGIFHWADDR
    P(SIOCGIFHWADDR);
#endif
#ifdef SIOCGIFINDEX
    P(SIOCGIFINDEX);
#endif
#ifdef SIOCGIFMAP
    P(SIOCGIFMAP);
#endif
#ifdef SIOCGIFMEM
    P(SIOCGIFMEM);
#endif
#ifdef SIOCGIFMETRIC
    P(SIOCGIFMETRIC);
#endif
#ifdef SIOCGIFMTU
    P(SIOCGIFMTU);
#endif
#ifdef SIOCGIFNAME
    P(SIOCGIFNAME);
#endif
#ifdef SIOCGIFNETMASK
    P(SIOCGIFNETMASK);
#endif
#ifdef SIOCGIFPFLAGS
    P(SIOCGIFPFLAGS);
#endif
#ifdef SIOCGIFSLAVE
    P(SIOCGIFSLAVE);
#endif
#ifdef SIOCGIFTXQLEN
    P(SIOCGIFTXQLEN);
#endif
#ifdef SIOCGPGRP
    P(SIOCGPGRP);
#endif
#ifdef SIOCGRARP
    P(SIOCGRARP);
#endif
#ifdef SIOCGSTAMP
    P(SIOCGSTAMP);
#endif
#ifdef SIOCGSTAMPNS
    P(SIOCGSTAMPNS);
#endif
#ifdef SIOCPROTOPRIVATE
    P(SIOCPROTOPRIVATE);
#endif
#ifdef SIOCRTMSG
    P(SIOCRTMSG);
#endif
#ifdef SIOCSARP
    P(SIOCSARP);
#endif
#ifdef SIOCSIFADDR
    P(SIOCSIFADDR);
#endif
#ifdef SIOCSIFBR
    P(SIOCSIFBR);
#endif
#ifdef SIOCSIFBRDADDR
    P(SIOCSIFBRDADDR);
#endif
#ifdef SIOCSIFDSTADDR
    P(SIOCSIFDSTADDR);
#endif
#ifdef SIOCSIFENCAP
    P(SIOCSIFENCAP);
#endif
#ifdef SIOCSIFFLAGS
    P(SIOCSIFFLAGS);
#endif
#ifdef SIOCSIFHWADDR
    P(SIOCSIFHWADDR);
#endif
#ifdef SIOCSIFHWBROADCAST
    P(SIOCSIFHWBROADCAST);
#endif
#ifdef SIOCSIFLINK
    P(SIOCSIFLINK);
#endif
#ifdef SIOCSIFMAP
    P(SIOCSIFMAP);
#endif
#ifdef SIOCSIFMEM
    P(SIOCSIFMEM);
#endif
#ifdef SIOCSIFMETRIC
    P(SIOCSIFMETRIC);
#endif
#ifdef SIOCSIFMTU
    P(SIOCSIFMTU);
#endif
#ifdef SIOCSIFNAME
    P(SIOCSIFNAME);
#endif
#ifdef SIOCSIFNETMASK
    P(SIOCSIFNETMASK);
#endif
#ifdef SIOCSIFPFLAGS
    P(SIOCSIFPFLAGS);
#endif
#ifdef SIOCSIFSLAVE
    P(SIOCSIFSLAVE);
#endif
#ifdef SIOCSIFTXQLEN
    P(SIOCSIFTXQLEN);
#endif
#ifdef SIOCSPGRP
    P(SIOCSPGRP);
#endif
#ifdef SIOCSRARP
    P(SIOCSRARP);
#endif
#ifdef SIOGIFINDEX
    P(SIOGIFINDEX);
#endif
#ifdef TCFLSH
    P(TCFLSH);
#endif
#ifdef TCGETA
    P(TCGETA);
#endif
#ifdef TCGETS
    P(TCGETS);
#endif
#ifdef TCGETX
    P(TCGETX);
#endif
#ifdef TCSBRK
    P(TCSBRK);
#endif
#ifdef TCSBRKP
    P(TCSBRKP);
#endif
#ifdef TCSETA
    P(TCSETA);
#endif
#ifdef TCSETAF
    P(TCSETAF);
#endif
#ifdef TCSETAW
    P(TCSETAW);
#endif
#ifdef TCSETS
    P(TCSETS);
#endif
#ifdef TCSETSF
    P(TCSETSF);
#endif
#ifdef TCSETSW
    P(TCSETSW);
#endif
#ifdef TCSETX
    P(TCSETX);
#endif
#ifdef TCSETXF
    P(TCSETXF);
#endif
#ifdef TCSETXW
    P(TCSETXW);
#endif
#ifdef TCXONC
    P(TCXONC);
#endif
#ifdef TIOCCBRK
    P(TIOCCBRK);
#endif
#ifdef TIOCCONS
    P(TIOCCONS);
#endif
#ifdef TIOCEXCL
    P(TIOCEXCL);
#endif
#ifdef TIOCGDEV
    P(TIOCGDEV);
#endif
#ifdef TIOCGETD
    P(TIOCGETD);
#endif
#ifdef TIOCGEXCL
    P(TIOCGEXCL);
#endif
#ifdef TIOCGICOUNT
    P(TIOCGICOUNT);
#endif
#ifdef TIOCGISO7816
    P(TIOCGISO7816);
#endif
#ifdef TIOCGLCKTRMIOS
    P(TIOCGLCKTRMIOS);
#endif
#ifdef TIOCGPGRP
    P(TIOCGPGRP);
#endif
#ifdef TIOCGPKT
    P(TIOCGPKT);
#endif
#ifdef TIOCGPTLCK
    P(TIOCGPTLCK);
#endif
#ifdef TIOCGPTN
    P(TIOCGPTN);
#endif
#ifdef TIOCGPTPEER
    P(TIOCGPTPEER);
#endif
#ifdef TIOCGRS485
    P(TIOCGRS485);
#endif
#ifdef TIOCGSERIAL
    P(TIOCGSERIAL);
#endif
#ifdef TIOCGSID
    P(TIOCGSID);
#endif
#ifdef TIOCGSOFTCAR
    P(TIOCGSOFTCAR);
#endif
#ifdef TIOCINQ
    P(TIOCINQ);
#endif
#ifdef TIOCLINUX
    P(TIOCLINUX);
#endif
#ifdef TIOCMBIC
    P(TIOCMBIC);
#endif
#ifdef TIOCMBIS
    P(TIOCMBIS);
#endif
#ifdef TIOCMGET
    P(TIOCMGET);
#endif
#ifdef TIOCMIWAIT
    P(TIOCMIWAIT);
#endif
#ifdef TIOCMSET
    P(TIOCMSET);
#endif
#ifdef TIOCM_CAR
    P(TIOCM_CAR);
#endif
#ifdef TIOCM_CD
    P(TIOCM_CD);
#endif
#ifdef TIOCM_CTS
    P(TIOCM_CTS);
#endif
#ifdef TIOCM_DSR
    P(TIOCM_DSR);
#endif
#ifdef TIOCM_DTR
    P(TIOCM_DTR);
#endif
#ifdef TIOCM_LE
    P(TIOCM_LE);
#endif
#ifdef TIOCM_LOOP
    P(TIOCM_LOOP);
#endif
#ifdef TIOCM_OUT1
    P(TIOCM_OUT1);
#endif
#ifdef TIOCM_OUT2
    P(TIOCM_OUT2);
#endif
#ifdef TIOCM_RI
    P(TIOCM_RI);
#endif
#ifdef TIOCM_RNG
    P(TIOCM_RNG);
#endif
#ifdef TIOCM_RTS
    P(TIOCM_RTS);
#endif
#ifdef TIOCM_SR
    P(TIOCM_SR);
#endif
#ifdef TIOCM_ST
    P(TIOCM_ST);
#endif
#ifdef TIOCNOTTY
    P(TIOCNOTTY);
#endif
#ifdef TIOCNXCL
    P(TIOCNXCL);
#endif
#ifdef TIOCOUTQ
    P(TIOCOUTQ);
#endif
#ifdef TIOCPKT
    P(TIOCPKT);
#endif
#ifdef TIOCPKT_DATA
    P(TIOCPKT_DATA);
#endif
#ifdef TIOCPKT_DOSTOP
    P(TIOCPKT_DOSTOP);
#endif
#ifdef TIOCPKT_FLUSHREAD
    P(TIOCPKT_FLUSHREAD);
#endif
#ifdef TIOCPKT_FLUSHWRITE
    P(TIOCPKT_FLUSHWRITE);
#endif
#ifdef TIOCPKT_IOCTL
    P(TIOCPKT_IOCTL);
#endif
#ifdef TIOCPKT_NOSTOP
    P(TIOCPKT_NOSTOP);
#endif
#ifdef TIOCPKT_START
    P(TIOCPKT_START);
#endif
#ifdef TIOCPKT_STOP
    P(TIOCPKT_STOP);
#endif
#ifdef TIOCSBRK
    P(TIOCSBRK);
#endif
#ifdef TIOCSCTTY
    P(TIOCSCTTY);
#endif
#ifdef TIOCSERCONFIG
    P(TIOCSERCONFIG);
#endif
#ifdef TIOCSERGETLSR
    P(TIOCSERGETLSR);
#endif
#ifdef TIOCSERGETMULTI
    P(TIOCSERGETMULTI);
#endif
#ifdef TIOCSERGSTRUCT
    P(TIOCSERGSTRUCT);
#endif
#ifdef TIOCSERGWILD
    P(TIOCSERGWILD);
#endif
#ifdef TIOCSERSETMULTI
    P(TIOCSERSETMULTI);
#endif
#ifdef TIOCSERSWILD
    P(TIOCSERSWILD);
#endif
#ifdef TIOCSER_TEMT
    P(TIOCSER_TEMT);
#endif
#ifdef TIOCSETD
    P(TIOCSETD);
#endif
#ifdef TIOCSIG
    P(TIOCSIG);
#endif
#ifdef TIOCSISO7816
    P(TIOCSISO7816);
#endif
#ifdef TIOCSLCKTRMIOS
    P(TIOCSLCKTRMIOS);
#endif
#ifdef TIOCSPGRP
    P(TIOCSPGRP);
#endif
#ifdef TIOCSPTLCK
    P(TIOCSPTLCK);
#endif
#ifdef TIOCSRS485
    P(TIOCSRS485);
#endif
#ifdef TIOCSSERIAL
    P(TIOCSSERIAL);
#endif
#ifdef TIOCSSOFTCAR
    P(TIOCSSOFTCAR);
#endif
#ifdef TIOCSTI
    P(TIOCSTI);
#endif
#ifdef TIOCVHANGUP
    P(TIOCVHANGUP);
#endif
#ifdef MADV_COLLAPSE
    P(MADV_COLLAPSE);
#endif
#ifdef MADV_DONTNEED_LOCKED
    P(MADV_DONTNEED_LOCKED);
#endif
#ifdef MADV_HWPOISON
    P(MADV_HWPOISON);
#endif
#ifdef MADV_POPULATE_READ
    P(MADV_POPULATE_READ);
#endif
#ifdef MADV_POPULATE_WRITE
    P(MADV_POPULATE_WRITE);
#endif
#ifdef MADV_SOFT_OFFLINE
    P(MADV_SOFT_OFFLINE);
#endif
#ifdef MAP_32BIT
    P(MAP_32BIT);
#endif
#ifdef MAP_DENYWRITE
    P(MAP_DENYWRITE);
#endif
#ifdef MAP_EXECUTABLE
    P(MAP_EXECUTABLE);
#endif
#ifdef MAP_FILE
    P(MAP_FILE);
#endif
#ifdef MAP_GROWSDOWN
    P(MAP_GROWSDOWN);
#endif
#ifdef MAP_HUGE_16GB
    P(MAP_HUGE_16GB);
#endif
#ifdef MAP_HUGE_16KB
    P(MAP_HUGE_16KB);
#endif
#ifdef MAP_HUGE_16MB
    P(MAP_HUGE_16MB);
#endif
#ifdef MAP_HUGE_1GB
    P(MAP_HUGE_1GB);
#endif
#ifdef MAP_HUGE_1MB
    P(MAP_HUGE_1MB);
#endif
#ifdef MAP_HUGE_256MB
    P(MAP_HUGE_256MB);
#endif
#ifdef MAP_HUGE_2GB
    P(MAP_HUGE_2GB);
#endif
#ifdef MAP_HUGE_2MB
    P(MAP_HUGE_2MB);
#endif
#ifdef MAP_HUGE_32MB
    P(MAP_HUGE_32MB);
#endif
#ifdef MAP_HUGE_512KB
    P(MAP_HUGE_512KB);
#endif
#ifdef MAP_HUGE_512MB
    P(MAP_HUGE_512MB);
#endif
#ifdef MAP_HUGE_64KB
    P(MAP_HUGE_64KB);
#endif
#ifdef MAP_HUGE_8MB
    P(MAP_HUGE_8MB);
#endif
#ifdef MAP_HUGE_MASK
    P(MAP_HUGE_MASK);
#endif
#ifdef MAP_HUGE_SHIFT
    P(MAP_HUGE_SHIFT);
#endif
#ifdef MAP_LOCKED
    P(MAP_LOCKED);
#endif
#ifdef MAP_NONBLOCK
    P(MAP_NONBLOCK);
#endif
#ifdef MAP_NORESERVE
    P(MAP_NORESERVE);
#endif
#ifdef MAP_SHARED_VALIDATE
    P(MAP_SHARED_VALIDATE);
#endif
#ifdef MAP_STACK
    P(MAP_STACK);
#endif
#ifdef MAP_SYNC
    P(MAP_SYNC);
#endif
#ifdef MAP_TYPE
    P(MAP_TYPE);
#endif
#ifdef MFD_ALLOW_SEALING
    P(MFD_ALLOW_SEALING);
#endif
#ifdef MFD_CLOEXEC
    P(MFD_CLOEXEC);
#endif
#ifdef MFD_HUGETLB
    P(MFD_HUGETLB);
#endif
#ifdef PROT_BTI
    P(PROT_BTI);
#endif
#ifdef PROT_GROWSDOWN
    P(PROT_GROWSDOWN);
#endif
#ifdef PROT_GROWSUP
    P(PROT_GROWSUP);
#endif
#ifdef PROT_MTE
    P(PROT_MTE);
#endif
#ifdef STATX_ALL
    P(STATX_ALL);
#endif
#ifdef STATX_ATIME
    P(STATX_ATIME);
#endif
#ifdef STATX_ATTR_APPEND
    P(STATX_ATTR_APPEND);
#endif
#ifdef STATX_ATTR_AUTOMOUNT
    P(STATX_ATTR_AUTOMOUNT);
#endif
#ifdef STATX_ATTR_COMPRESSED
    P(STATX_ATTR_COMPRESSED);
#endif
#ifdef STATX_ATTR_DAX
    P(STATX_ATTR_DAX);
#endif
#ifdef STATX_ATTR_ENCRYPTED
    P(STATX_ATTR_ENCRYPTED);
#endif
#ifdef STATX_ATTR_IMMUTABLE
    P(STATX_ATTR_IMMUTABLE);
#endif
#ifdef STATX_ATTR_MOUNT_ROOT
    P(STATX_ATTR_MOUNT_ROOT);
#endif
#ifdef STATX_ATTR_NODUMP
    P(STATX_ATTR_NODUMP);
#endif
#ifdef STATX_ATTR_VERITY
    P(STATX_ATTR_VERITY);
#endif
#ifdef STATX_ATTR_WRITE_ATOMIC
    P(STATX_ATTR_WRITE_ATOMIC);
#endif
#ifdef STATX_BASIC_STATS
    P(STATX_BASIC_STATS);
#endif
#ifdef STATX_BLOCKS
    P(STATX_BLOCKS);
#endif
#ifdef STATX_BTIME
    P(STATX_BTIME);
#endif
#ifdef STATX_CTIME
    P(STATX_CTIME);
#endif
#ifdef STATX_DIOALIGN
    P(STATX_DIOALIGN);
#endif
#ifdef STATX_GID
    P(STATX_GID);
#endif
#ifdef STATX_INO
    P(STATX_INO);
#endif
#ifdef STATX_MNT_ID
    P(STATX_MNT_ID);
#endif
#ifdef STATX_MNT_ID_UNIQUE
    P(STATX_MNT_ID_UNIQUE);
#endif
#ifdef STATX_MODE
    P(STATX_MODE);
#endif
#ifdef STATX_MTIME
    P(STATX_MTIME);
#endif
#ifdef STATX_NLINK
    P(STATX_NLINK);
#endif
#ifdef STATX_SIZE
    P(STATX_SIZE);
#endif
#ifdef STATX_SUBVOL
    P(STATX_SUBVOL);
#endif
#ifdef STATX_TYPE
    P(STATX_TYPE);
#endif
#ifdef STATX_UID
    P(STATX_UID);
#endif
#ifdef STATX_WRITE_ATOMIC
    P(STATX_WRITE_ATOMIC);
#endif
#ifdef S_IEXEC
    P(S_IEXEC);
#endif
#ifdef S_IFBLK
    P(S_IFBLK);
#endif
#ifdef S_IFCHR
    P(S_IFCHR);
#endif
#ifdef S_IFDIR
    P(S_IFDIR);
#endif
#ifdef S_IFIFO
    P(S_IFIFO);
#endif
#ifdef S_IFLNK
    P(S_IFLNK);
#endif
#ifdef S_IFMT
    P(S_IFMT);
#endif
#ifdef S_IFREG
    P(S_IFREG);
#endif
#ifdef S_IFSOCK
    P(S_IFSOCK);
#endif
#ifdef S_IREAD
    P(S_IREAD);
#endif
#ifdef S_ISGID
    P(S_ISGID);
#endif
#ifdef S_ISUID
    P(S_ISUID);
#endif
#ifdef S_ISVTX
    P(S_ISVTX);
#endif
#ifdef S_IWRITE
    P(S_IWRITE);
#endif
#ifdef UTIME_NOW
    P(UTIME_NOW);
#endif
#ifdef UTIME_OMIT
    P(UTIME_OMIT);
#endif
#ifdef CLOCKS_PER_SEC
    P(CLOCKS_PER_SEC);
#endif
#ifdef CLOCK_BOOTTIME
    P(CLOCK_BOOTTIME);
#endif
#ifdef CLOCK_BOOTTIME_ALARM
    P(CLOCK_BOOTTIME_ALARM);
#endif
#ifdef CLOCK_MONOTONIC
    P(CLOCK_MONOTONIC);
#endif
#ifdef CLOCK_MONOTONIC_COARSE
    P(CLOCK_MONOTONIC_COARSE);
#endif
#ifdef CLOCK_MONOTONIC_RAW
    P(CLOCK_MONOTONIC_RAW);
#endif
#ifdef CLOCK_PROCESS_CPUTIME_ID
    P(CLOCK_PROCESS_CPUTIME_ID);
#endif
#ifdef CLOCK_REALTIME
    P(CLOCK_REALTIME);
#endif
#ifdef CLOCK_REALTIME_ALARM
    P(CLOCK_REALTIME_ALARM);
#endif
#ifdef CLOCK_REALTIME_COARSE
    P(CLOCK_REALTIME_COARSE);
#endif
#ifdef CLOCK_SGI_CYCLE
    P(CLOCK_SGI_CYCLE);
#endif
#ifdef CLOCK_TAI
    P(CLOCK_TAI);
#endif
#ifdef CLOCK_THREAD_CPUTIME_ID
    P(CLOCK_THREAD_CPUTIME_ID);
#endif
#ifdef TIMER_ABSTIME
    P(TIMER_ABSTIME);
#endif
#ifdef TIME_UTC
    P(TIME_UTC);
#endif
#ifdef TSS_DTOR_ITERATIONS
    P(TSS_DTOR_ITERATIONS);
#endif
#ifdef L_INCR
    P(L_INCR);
#endif
#ifdef L_SET
    P(L_SET);
#endif
#ifdef L_XTND
    P(L_XTND);
#endif
#ifdef SEEK_DATA
    P(SEEK_DATA);
#endif
#ifdef SEEK_HOLE
    P(SEEK_HOLE);
#endif
    return 0;
}
