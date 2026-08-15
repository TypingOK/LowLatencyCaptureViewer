#include "audio/AudioLatencyStats.h"

#include <atomic>
#include <barrier>
#include <thread>
#include <vector>

int wmain() {
    AudioLatencyStats stats;
    stats.RequestReset(0, 2000);
    stats.Observe(480, 0, 480, 1000);
    if (stats.Snapshot(1000).samples) return 1;
    stats.Observe(480, 0, 480, 2000);
    stats.Observe(960, 0, 480, 3000);
    auto snapshot = stats.Snapshot();
    if (snapshot.currentUs != 30000 || snapshot.minimumUs != 20000 ||
        snapshot.maximumUs != 30000 || snapshot.averageUs != 25000 ||
        snapshot.samples != 2) return 2;
    stats.Observe(480, 0, 0, 14000);
    if (stats.Snapshot().recentAverageUs != 10000) return 3;

    std::vector<std::thread> resetWriters;
    for (uint64_t writer = 0; writer < 16; ++writer) {
        resetWriters.emplace_back([&stats, writer] {
            for (int request = 0; request < 100; ++request)
                stats.RequestReset((writer << 40) + request, 70000 + writer);
        });
    }
    for (auto& writer : resetWriters) writer.join();

    const uint64_t large = (1ull << 55) + 1000;
    stats.RequestReset(large, 100000);
    stats.Observe(480, 0, 0, large + 99999);
    if (stats.Snapshot().samples) return 4;
    stats.Observe(480, 0, 0, large + 100000);
    if (stats.Snapshot().samples != 1) return 5;

    // Each reset request is acknowledged only after the producer has executed
    // Observe. This handshake guarantees that Observe consumes all 2,000 reset
    // requests while the snapshot reader runs, instead of relying on scheduler
    // timing between two independent short loops.
    AudioLatencyStats concurrent;
    std::barrier start(3);
    std::atomic<uint64_t> requested{0};
    std::atomic<uint64_t> observed{0};
    std::atomic<bool> done{false};
    std::atomic<bool> valid{true};
    std::thread producer([&] {
        start.arrive_and_wait();
        for (uint64_t request = 1; request <= 2000; ++request) {
            while (requested.load(std::memory_order_acquire) < request)
                std::this_thread::yield();
            concurrent.Observe(static_cast<uint32_t>(request % 960), 0, 0,
                               100000 + request);
            observed.store(request, std::memory_order_release);
        }
        done.store(true, std::memory_order_release);
    });
    std::thread resetter([&] {
        start.arrive_and_wait();
        for (uint64_t request = 1; request <= 2000; ++request) {
            concurrent.RequestReset(request, 0);
            requested.store(request, std::memory_order_release);
            while (observed.load(std::memory_order_acquire) < request)
                std::this_thread::yield();
        }
    });
    std::thread reader([&] {
        start.arrive_and_wait();
        while (!done.load(std::memory_order_acquire)) {
            const auto value = concurrent.Snapshot();
            if (value.samples &&
                !(value.minimumUs <= value.currentUs &&
                  value.currentUs <= value.maximumUs))
                valid.store(false, std::memory_order_relaxed);
        }
    });
    producer.join();
    resetter.join();
    reader.join();
    if (observed.load() != 2000 || !valid.load()) return 6;

    concurrent.RequestReset(200000, 0);
    concurrent.Observe(480, 0, 0, 200000);
    if (concurrent.Snapshot().samples != 1) return 7;
    return 0;
}
