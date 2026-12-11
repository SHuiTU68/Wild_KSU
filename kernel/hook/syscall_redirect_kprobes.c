// SPDX-License-Identifier: GPL-2.0
/*
 * kprobes syscall-redirect backend for KernelSU / Wild KSU
 *
 * The default backend redirects hooked syscalls with the "sys_enter"
 * tracepoint: the tracepoint callback rewrites the user-mode pt_regs so the
 * kernel dispatches the call to KernelSU's dispatcher slot, which then hands
 * control to the registered hook for the original syscall number.
 *
 * This file provides the same redirect using a kprobe instead of a tracepoint,
 * which keeps the classic KernelSU kprobes hooking style available when
 * tracepoints are unwanted (or disabled), for both built-in and LKM builds.
 * Instead of interrupting every syscall (and having to emulate skipped
 * instructions), the probe sits on the architecture's syscall dispatch helper
 * and the pre-handler only rewrites the in-flight registers.  The hook body
 * still runs later, in normal syscall context, through the shared dispatcher
 * slot: no hook code ever runs inside kprobe context.
 *
 * Selected by CONFIG_KSU_HOOK_KPROBES; the manager falls back to the tracepoint
 * backend when the helper symbol cannot be probed.
 */

#include <linux/kprobes.h>
#include <linux/ptrace.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/compat.h>
#include <asm/unistd.h>
#include <asm/syscall.h>

#include "arch.h"
#include "klog.h" // IWYU pragma: keep
#include "hook/syscall_hook.h"

#if defined(__aarch64__)

#ifndef __NR_syscalls
/* arm64 exposes 441 entries; keep a generous upper bound otherwise. */
#define __NR_syscalls 512
#endif

static struct kprobe *ksu_redirect_kp;

/*
 * Probe the arm64 syscall dispatch helper:
 *
 *     static long invoke_syscall(struct pt_regs *regs, long scno, ...)
 *
 * regs  (x0) points at the user-mode pt_regs the kernel is about to dispatch
 * scno  (x1) is the syscall number that will index sys_call_table
 *
 * x8 already holds the original syscall number and is what the dispatcher
 * reads back, so it is left untouched.  Only "scno" and the syscallno field
 * are rewritten to point at the dispatcher slot.
 */
static int ksu_redirect_pre_handler(struct kprobe *p, struct pt_regs *regs)
{
    struct pt_regs *user_regs = (struct pt_regs *)regs->regs[0];
    long nr = (long)regs->regs[1];

    if (ksu_dispatcher_nr < 0)
        return 0;

    if (unlikely(is_compat_task()))
        return 0;

    if (unlikely(!user_regs))
        return 0;

    if (nr < 0 || nr >= __NR_syscalls)
        nr = (long)user_regs->syscallno;
    if (nr < 0 || nr >= __NR_syscalls || nr == ksu_dispatcher_nr)
        return 0;

    if (!ksu_has_syscall_hook((int)nr))
        return 0;

    user_regs->syscallno = ksu_dispatcher_nr;
    regs->regs[1] = ksu_dispatcher_nr;

    return 0;
}

/*
 * Both helpers take (struct pt_regs *regs, <scno>, ...) and hand the same
 * register pair to the dispatcher below, so one pre-handler serves both.
 * invoke_syscall is the innermost (ideal, fewest side effects); el0_svc_common
 * is the outer fallback for kernels where invoke_syscall got inlined away.
 */
static const char *const ksu_redirect_symbols[] = {
    "invoke_syscall",
    "el0_svc_common",
    NULL,
};

int ksu_kprobe_redirect_init(void)
{
    int i;

    ksu_redirect_kp = kzalloc(sizeof(*ksu_redirect_kp), GFP_KERNEL);
    if (!ksu_redirect_kp)
        return -ENOMEM;

    for (i = 0; ksu_redirect_symbols[i]; i++) {
        memset(ksu_redirect_kp, 0, sizeof(*ksu_redirect_kp));
        ksu_redirect_kp->symbol_name = ksu_redirect_symbols[i];
        ksu_redirect_kp->pre_handler = ksu_redirect_pre_handler;

        if (register_kprobe(ksu_redirect_kp) == 0) {
            pr_info("kprobe_redirect: probing %s\n", ksu_redirect_symbols[i]);
            return 0;
        }
        pr_warn("kprobe_redirect: cannot probe %s\n", ksu_redirect_symbols[i]);
    }

    kfree(ksu_redirect_kp);
    ksu_redirect_kp = NULL;
    return -ENOENT;
}

void ksu_kprobe_redirect_exit(void)
{
    if (!ksu_redirect_kp)
        return;

    unregister_kprobe(ksu_redirect_kp);
    kfree(ksu_redirect_kp);
    ksu_redirect_kp = NULL;
    pr_info("kprobe_redirect: unregistered\n");
}

#else /* !__aarch64__ */

/* The kprobes backend is arm64-only; other arches use the tracepoint path. */
int ksu_kprobe_redirect_init(void)
{
    return -EOPNOTSUPP;
}

void ksu_kprobe_redirect_exit(void)
{
}

#endif
