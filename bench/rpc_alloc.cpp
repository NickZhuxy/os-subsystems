// Diagnostic builds only. Count executable references to scalar operator new.
#include <atomic>
#include <cstddef>
#include <cstdio>
namespace {
std::atomic<unsigned long> calls{}, bytes{};
struct Report {
    ~Report() { std::fprintf(stderr,"new calls=%lu requested_bytes=%lu\n",calls.load(),bytes.load()); }
} report;
}
extern "C" void* __real__Znwm(std::size_t);
extern "C" void* __wrap__Znwm(std::size_t n) {
    calls.fetch_add(1,std::memory_order_relaxed);
    bytes.fetch_add(n,std::memory_order_relaxed);
    return __real__Znwm(n);
}
