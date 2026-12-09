// Linux port: bionic's TLS_SLOT_APP on glibc.
// The rewriter's Android target (patch_nso.py DM_TARGET=android) reads a guest thread's slot block as tpidr_el0[2], and loader.c keeps it there: on bionic that
// word is TLS_SLOT_APP, reserved for the app. glibc on arm64 has TLS variant I: tpidr_el0 points at a 16-byte TCB (dtv, private), and the executable's own TLS
// block starts right after it, at tp + roundup(16, the PT_TLS alignment). So tpidr_el0[2] is the first word of the executable's TLS block. This variable is
// that word: this object is linked first (linux/build.py), and its section is .tdata, which the linker puts before every .tbss (a zero-initialized __thread in
// .tbss would come after every other object's .tdata). dm_tls_slot_check (a constructor, before any guest code) stops the host if the layout is not that,
// rather than letting rewritten code read another variable as its slot block. build.py also checks the executable's PT_TLS alignment is at most 16.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

__attribute__((section(".tdata"), used, aligned(8))) __thread void *dm_tls_slot = 0;

static void *tp_now(void) { void *tp; __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp)); return tp; }

__attribute__((constructor(101))) static void dm_tls_slot_check(void) {
    void **want = (void **)tp_now() + 2;
    if ((void *)&dm_tls_slot != (void *)want) {
        fprintf(stderr, "[RED] linux: the guest thread slot is at %p, not tpidr_el0[2] (%p): the executable's TLS layout is not the one the rewritten code reads "
                        "(link linux/tls_slot.c first, keep every TLS variable's alignment at most 16)\n", (void *)&dm_tls_slot, (void *)want);
        _Exit(70);
    }
}
