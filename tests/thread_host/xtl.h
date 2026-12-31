#pragma once
#include <cstdlib>
#include <initializer_list>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <atomic>
using DWORD=unsigned;
using LPVOID=void*;
using HRESULT=int;
#define WINAPI
#define SUCCEEDED(x) ((x)>=0)
#define FAILED(x) ((x)<0)
#define ZeroMemory(x,n) std::memset(x,0,n)
enum {TRUE=1,FALSE=0,WAIT_TIMEOUT=258,THREAD_PRIORITY_ABOVE_NORMAL=1};
constexpr unsigned INFINITE=~0u;
namespace test {
enum Hook {Cursor,Capture,Audio,Lock,Unlock,None};
inline const char *label[]={"GetCurrentPosition","ds_capture","ds_audio","Lock","Unlock","none"};
inline thread_local bool reader=false;
struct Schedule {
    std::mutex mutex;
    std::condition_variable cv;
    unsigned credits=0, parked=0, seen=0, target=1;
    bool blocked=false, reached=false, release=false, finished=false, quit=false;
    Hook hook=None;
    std::atomic_uint tick{0}, cursor{0};
} inline s;
template<class F> void wait(std::unique_lock<std::mutex>& lock,F predicate){
    if(!s.cv.wait_for(lock,std::chrono::seconds(5),predicate)){
        std::fprintf(stderr,"timeout hook=%s parked=%u reached=%d blocked=%d finished=%d\n",
                     label[s.hook],s.parked,s.reached,s.blocked,s.finished);
        std::abort();
    }
}
inline void gate(Hook site) {
    std::unique_lock<std::mutex> l(s.mutex);
    if(s.hook!=site || ++s.seen!=s.target) return;
    s.reached=true;
    s.cv.notify_all();
    wait(l,[]{return s.release;});
    s.hook=None;
}
}
inline DWORD GetTickCount(){return test::s.tick.load();}
// Instrument contention directly, without relying on timing limits or yield/sleep.
struct CRITICAL_SECTION {
    std::mutex m;
    std::condition_variable cv;
    std::thread::id owner;
    unsigned count=0;
};
inline void InitializeCriticalSection(CRITICAL_SECTION *c){assert(!c->count);}
inline void DeleteCriticalSection(CRITICAL_SECTION *c){assert(!c->count);}
inline void EnterCriticalSection(CRITICAL_SECTION *c){
    std::unique_lock<std::mutex> l(c->m);
    auto id=std::this_thread::get_id();
    if(c->count && c->owner!=id && test::reader){
        std::lock_guard<std::mutex> g(test::s.mutex);
        test::s.blocked=true;
        test::s.cv.notify_all();
    }
    c->cv.wait(l,[&]{return c->count==0 || c->owner==id;});
    c->owner=id;
    ++c->count;
}
inline int TryEnterCriticalSection(CRITICAL_SECTION *c){
    std::unique_lock<std::mutex> l(c->m);
    auto id=std::this_thread::get_id();
    if(c->count && c->owner!=id) return 0;
    c->owner=id;
    ++c->count;
    return 1;
}
inline void LeaveCriticalSection(CRITICAL_SECTION *c){
    std::unique_lock<std::mutex> l(c->m);
    assert(c->owner==std::this_thread::get_id() && c->count);
    if(!--c->count) c->cv.notify_one();
}
struct hnd {std::thread t;};
using HANDLE=hnd*;
inline HANDLE CreateEvent(void*,int,int,void*){return new hnd;}
inline DWORD SetEvent(HANDLE){
    std::lock_guard<std::mutex> l(test::s.mutex);
    test::s.quit=true;
    test::s.cv.notify_all();
    return 1;
}
inline HANDLE CreateThread(void*,int,DWORD(*func)(void*),void*,int,void*){
    auto h=new hnd;
    h->t=std::thread(func,nullptr);
    return h;
}
inline int SetThreadPriority(HANDLE,int){return 1;}
inline DWORD WaitForSingleObject(HANDLE h,DWORD ms){
    using namespace test;
    if(ms==INFINITE){h->t.join();return 0;}
    std::unique_lock<std::mutex> l(s.mutex);
    ++s.parked;
    s.cv.notify_all();
    wait(l,[]{return s.quit || s.credits;});
    if(s.quit) return 0;
    --s.credits;
    return WAIT_TIMEOUT;
}
inline void CloseHandle(HANDLE h){delete h;}
