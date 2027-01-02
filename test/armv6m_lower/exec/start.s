/* QEMU user-mode harness: exit with main's result. Not board startup. */
.syntax unified
.thumb
.global _start
.thumb_func
_start:
    bl main
    movs r7, #1
    svc #0
