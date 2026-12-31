// PC-only stand-in for the timing and locking calls used in audio.cpp.
// Tests drive the actual pump manually at known times.
#pragma once
#include <cassert>
#include <cstdio>
#include <cstring>
using DWORD=unsigned;
using HANDLE=void*;
using LPVOID=void*;
using HRESULT=int;
using CRITICAL_SECTION=int;
#define WINAPI
#define FAILED(x) ((x)<0)
#define SUCCEEDED(x) ((x)>=0)
#define ZeroMemory(p,n) std::memset(p,0,n)
enum { TRUE=1,FALSE=0,WAIT_TIMEOUT=258,THREAD_PRIORITY_ABOVE_NORMAL=1 };
constexpr unsigned INFINITE=~0u;
inline unsigned ticks,played;
inline DWORD GetTickCount(){return ticks;}
inline void InitializeCriticalSection(int *p){*p=0;}
inline void EnterCriticalSection(int *p){assert(*p==0);++*p;}
inline void LeaveCriticalSection(int *p){assert(*p==1);--*p;}
inline void DeleteCriticalSection(int *p){assert(*p==0);}
inline HANDLE CreateEvent(void*,int,int,void*) {return &ticks;}
inline int SetEvent(HANDLE) {return 1;}
inline HANDLE CreateThread(void*,int,DWORD(*)(void*),void*,int,void*) {return &played;}
inline int SetThreadPriority(HANDLE,int){return 1;}
inline DWORD WaitForSingleObject(HANDLE,DWORD){return 0;}
inline void CloseHandle(HANDLE){}
