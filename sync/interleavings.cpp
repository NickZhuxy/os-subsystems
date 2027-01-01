#include "os/queue.hpp"
#include "os/synchronization.hpp"
#include "os/test.hpp"
#include <barrier>
#include <chrono>
#include <csignal>
#include <iostream>
#include <mutex>
#include <pthread.h>
#include <random>
#include <thread>
#include <vector>

using namespace os::sync;
namespace {
thread_local volatile std::sig_atomic_t interrupted = 0;
void notify(int) { interrupted = 1; }

// Signal delivery may interrupt a real futex wait or race entry into it.
// The signal never supplies a permit or unlocks the mutex.
void signals() {
    struct sigaction action{};
    action.sa_handler = notify;
    sigemptyset(&action.sa_mask);
    CHECK(sigaction(SIGUSR1, &action, nullptr) == 0);
    FutexMutex mutex;
    Semaphore permits(0);
    constexpr int workers = 8, rounds = 96;
    std::barrier ready(workers+1), done(workers+1);
    std::vector<std::thread> threads;
    int sum = 0;
    std::atomic<int> observed{0};
    for (int i=0; i<workers; ++i) threads.emplace_back([&] {
        for (int r=0; r<rounds; ++r) {
            interrupted = 0;
            ready.arrive_and_wait();
            if (r%2 == 0) permits.acquire();
            {
                std::lock_guard lock(mutex);
                ++sum;
            }
            if (interrupted) ++observed;
            done.arrive_and_wait();
        }
    });
    for (int r=0; r<rounds; ++r) {
        mutex.lock();
        ready.arrive_and_wait();
        if (r%4<2) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (auto& t : threads) CHECK(pthread_kill(t.native_handle(),SIGUSR1)==0);
        if (r%2 == 0) {
            permits.release(3);
            std::this_thread::yield();
            permits.release(workers-3);
        }
        mutex.unlock();
        done.arrive_and_wait();
        CHECK(sum == (r+1)*workers);
        CHECK(!permits.try_acquire());
    }
    for (auto& t : threads) t.join();
    std::cout << "increments=" << sum << " signal observations=" << observed.load() << std::endl;
}

// Each producer has at most one unconsumed operation of its own. A successful
// enqueue guarantees enough items for every outstanding matching dequeue.
void lifecycle(unsigned capacity, unsigned workers, unsigned seed) {
    constexpr int batches=128, items=32;
    const auto total = workers*batches*items;
    auto seen = std::make_unique<std::atomic<unsigned>[]>(total);
    HazardQueue queue(capacity);
    std::barrier gate(workers+2);
    std::atomic<unsigned> active{workers};
    std::vector<std::thread> threads;
    for (unsigned r=0; r<2; ++r) threads.emplace_back([&] {
        gate.arrive_and_wait();
        while (active.load()) {
            queue.reclaim();
            std::this_thread::yield();
        }
    });
    for (unsigned w=0; w<workers; ++w) threads.emplace_back([&,w] {
        std::mt19937 rng(seed+w);
        gate.arrive_and_wait();
        for (int b=0; b<batches; ++b) {
            auto token = queue.participate();
            for (int k=0; k<items; ++k) {
                auto value = (w*batches+b)*items+k;
                while (!queue.enqueue(token,value)) std::this_thread::yield();
                if ((rng()&3)==0) std::this_thread::yield();
                auto got = queue.dequeue(token);
                CHECK(got && *got<total);
                CHECK(seen[*got].fetch_add(1)==0);
            }
        }
        --active;
    });
    for (auto& t : threads) t.join();
    queue.reclaim();
    auto final = queue.participate();
    CHECK(!queue.dequeue(final));
    CHECK(queue.retired_count()==total && queue.reclaimed_count()==total);
    for (unsigned i=0; i<total; ++i) CHECK(seen[i]==1);
    std::cout << "capacity=" << capacity << " workers=" << workers
              << " seed=" << seed << " exact_once=" << total << std::endl;
}
}
int main() {
    signals();
    for (auto capacity : {1U,3U,17U}) for (auto workers : {2U,8U,16U})
        lifecycle(capacity,workers,1009*capacity+workers);
}
