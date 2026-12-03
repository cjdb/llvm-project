//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Linux implementation of pthread_sigqueue.
///
//===----------------------------------------------------------------------===//

#include "src/signal/pthread_sigqueue.h"

#include "hdr/errno_macros.h"
#include "hdr/signal_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/pid_t.h"
#include "hdr/types/pthread_t.h"
#include "hdr/types/siginfo_t.h"
#include "hdr/types/union_sigval.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/getpid.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/getuid.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/rt_tgsigqueueinfo.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/config.h"
#include "src/__support/macros/null_check.h"
#include "src/__support/threads/thread.h"
#include "src/__support/threads/thread_attributes.h"

namespace LIBC_NAMESPACE_DECL {

static_assert(sizeof(pthread_t) == sizeof(LIBC_NAMESPACE::Thread),
              "Mismatch between pthread_t and internal Thread.");

LLVM_LIBC_FUNCTION(int, pthread_sigqueue,
                   (pthread_t th, int sig, const union sigval value)) {
  // Linux has no pthread_sigqueue syscall: pthread_t is a userspace Thread
  // handle whose ThreadAttributes must be unpacked and validated (signal
  // range and non-exiting TID), and SYS_rt_tgsigqueueinfo requires a
  // userspace-constructed siginfo_t (SI_QUEUE, caller PID/UID, si_value),
  // returning positive error codes directly without mutating libc_errno.
  // Unlike pthread_kill (which delegates to Thread::kill), rt_tgsigqueueinfo
  // has no other callers inside Thread, so this invokes the wrapper directly.
  auto *thread = reinterpret_cast<Thread *>(&th);
  LIBC_CRASH_ON_NULLPTR(thread->attrib);

  if (sig < 0 || sig >= NSIG)
    return EINVAL;

  ThreadAttributes *const attrib = thread->attrib;
  if (attrib->tid <= 0 ||
      attrib->detach_state.load(cpp::MemoryOrder::ACQUIRE) ==
          static_cast<uint32_t>(DetachState::EXITING))
    return ESRCH;

  const pid_t pid = linux_syscalls::getpid();
  siginfo_t info{};
  info.si_signo = sig;
  info.si_code = SI_QUEUE;
  info.si_pid = pid;
  info.si_uid = linux_syscalls::getuid();
  info.si_value = value;

  ErrorOr<int> result =
      linux_syscalls::rt_tgsigqueueinfo(pid, attrib->tid, sig, &info);
  if (!result.has_value())
    return result.error();
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL
