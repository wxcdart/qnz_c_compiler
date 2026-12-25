#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_FILE_LOCKF_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_FILE_LOCKF_H

/* Match musl features.h without adding feature macros to the virtual path.
 * fcntl.h uses the extension predicate; unistd.h also accepts X/Open. */
#define ZC_FILE_LOCKF_EXT_VISIBLE \
    "defined(_GNU_SOURCE) || defined(_ALL_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || " \
    "(!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))"

#endif
