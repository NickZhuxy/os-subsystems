#include "os/vm.hpp"
#include "os/test.hpp"
#include <cerrno>
#include <iostream>
#include <system_error>
#include <unistd.h>

static bool fail_write, fail_read;
extern "C" {
ssize_t __real_pwrite(int,const void*,size_t,off_t);
ssize_t __real_pread(int,void*,size_t,off_t);
ssize_t __wrap_pwrite(int fd,const void* buf,size_t n,off_t off) {
    if (fail_write) { errno=ENOSPC; return -1; }
    return __real_pwrite(fd,buf,n,off);
}
ssize_t __wrap_pread(int fd,void* buf,size_t n,off_t off) {
    if (fail_read) {
        if (n==os::vm::page_size) return __real_pread(fd,buf,n/2,off);
        errno=EIO;
        return -1;
    }
    return __real_pread(fd,buf,n,off);
}
}
int main() {
    using namespace os::vm;
    int failures=0;
    for (auto policy : {Replacement::fifo,Replacement::clock,Replacement::aging}) {
        for (bool read : {false,true}) {
            try {
                Memory memory({1,2,8,policy});
                memory.write(0,42);
                if (read) memory.write(page_size,73);
                fail_write=!read;
                fail_read=read;
                check_throws<std::system_error>([&]{memory.read(read ? 0 : page_size);});
                fail_write=fail_read=false;
                memory.validate();
                CHECK(memory.read(read ? page_size : 0)==(read ? 73 : 42));
                if (!read) memory.write(page_size,73);
                CHECK(memory.read(0)==42);
                CHECK(memory.read(page_size)==73);
                CHECK(memory.statistics().swap_reads==2);
                memory.validate();
                std::cout << "PASS policy=" << int(policy) << " read=" << read << '\n';
            } catch (const std::exception& e) {
                std::cerr << "FAIL policy=" << int(policy) << " read=" << read << " " << e.what() << '\n';
                ++failures;
            }
        }
    }
    return failures ? 1 : 0;
}
