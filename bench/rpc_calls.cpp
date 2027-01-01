// Link-time probes for diagnostic runs only. The reactor and client each
// perform socket I/O on one thread. Count wall time including descheduling.
#include <sys/epoll.h>
#include <sys/socket.h>
#include <chrono>
#include <cstdio>
#include <cerrno>

namespace {
using Clock = std::chrono::steady_clock;
struct Count {
    const char* name;
    long calls=0, nanos=0, again=0;
    ~Count() {
        if (calls) std::fprintf(stderr,"%s calls=%ld elapsed_ns=%ld eagain=%ld\n",name,calls,nanos,again);
    }
    template<class F> auto measure(F action) {
        auto begin = Clock::now();
        auto result = action();
        int error = errno;
        nanos += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begin).count();
        ++calls;
        if (result<0 && error==EAGAIN) ++again;
        errno = error;
        return result;
    }
};
thread_local Count tx{"send"}, batch{"sendmsg"}, rx{"recv"}, mod{"modify"}, wait_events{"epoll_wait"};
}
extern "C" {
ssize_t __real_sendmsg(int,const msghdr*,int);
ssize_t __wrap_sendmsg(int fd,const msghdr* msg,int flags) {
    return batch.measure([&]{return __real_sendmsg(fd,msg,flags);});
}
ssize_t __real_send(int,const void*,size_t,int);
ssize_t __wrap_send(int fd,const void* data,size_t n,int flags) {
    return tx.measure([&]{return __real_send(fd,data,n,flags);});
}
ssize_t __real_recv(int,void*,size_t,int);
ssize_t __wrap_recv(int fd,void* data,size_t n,int flags) {
    return rx.measure([&]{return __real_recv(fd,data,n,flags);});
}
int __real_epoll_ctl(int,int,int,epoll_event*);
int __wrap_epoll_ctl(int ep,int op,int fd,epoll_event* event) {
    auto call = [&]{return __real_epoll_ctl(ep,op,fd,event);};
    return op == EPOLL_CTL_MOD ? mod.measure(call) : call();
}
int __real_epoll_wait(int,epoll_event*,int,int);
int __wrap_epoll_wait(int ep,epoll_event* events,int n,int ms) {
    return wait_events.measure([&]{return __real_epoll_wait(ep,events,n,ms);});
}
}
