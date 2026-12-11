// F9 writes every guest thread's registers and the code addresses on its stack to the log: where a hang is.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "common/debug_dump.h"
#include "core/log.h"
#include "kernel/kernel.h"

bool DebugMessage(void*, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t*) {
    if (msg != WM_KEYDOWN || wp != VK_F9 || (lp & (1 << 30))) return false;  // not a repeat
    LOGE("F9: guest threads");
    for (auto& t : kernel::Threads()) {
        if (!t->ctx) continue;
        LOGE("thread %X, stack top %08X, suspend %d", t->id, t->stack_top, t->suspend.load());
        kernel::LogGuestStack(*t->ctx, 320);  // racy by design: the thread keeps running
    }
    logx::Flush();
    return false;
}
