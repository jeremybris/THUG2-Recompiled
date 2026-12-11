#pragma once
#include <cstdint>

// GameInfo::message: F9 logs the guest threads' stacks
bool DebugMessage(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
