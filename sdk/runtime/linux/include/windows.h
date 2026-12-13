// local patch, Linux: the Win32 types the runtime's shared code is written with (DWORD, HRESULT, GUID, RECT ...), from
// Microsoft's DirectX-Headers; no Win32 functions
#pragma once
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <wsl/winadapter.h>

// message boxes, as the shared code asks for them (runtime/linux/main.cpp shows them with SDL)
#define MB_OK 0x0u
#define MB_YESNO 0x4u
#define MB_ICONERROR 0x10u
#define MB_ICONWARNING 0x30u
#define MB_DEFBUTTON2 0x100u
#define MB_TOPMOST 0x40000u
#define IDOK 1
#define IDYES 6
#define IDNO 7
int MessageBoxW(const void* owner, const wchar_t* text, const wchar_t* title, unsigned flags);

// the two window messages and keys GameInfo::message is given on Linux (key downs: wp the key, lp bit 30 a repeat)
#define WM_KEYDOWN 0x0100u
#define WM_CLOSE 0x0010u
#define VK_F3 0x72
#define VK_F9 0x78

#include <unistd.h>
inline void Sleep(unsigned ms) { usleep(ms * 1000u); }
