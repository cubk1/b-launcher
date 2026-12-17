#include <core/base/thread_pool.hpp>

#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace blb = b_launcher_base;

static int failures = 0;

#define CHECK(expr)                                                                            \
    do {                                                                                       \
        if (!(expr)) {                                                                         \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);             \
            failures++;                                                                        \
        }                                                                                      \
    } while (0)

int main() {
    {
        blb::thread_pool pool(4);
        CHECK(pool.size() == 4);
        CHECK(!pool.in_worker());

        auto fut = pool.submit([&pool] {
            CHECK(pool.in_worker());
            return 42;
        });
        CHECK(fut.get() == 42);

        auto failFut = pool.submit([]() -> int { throw std::runtime_error("boom"); });
        bool caught = false;
        try {
            (void) failFut.get();
        } catch (const std::runtime_error&) {
            caught = true;
        }
        CHECK(caught);

        constexpr size_t N = 2000;
        std::vector<int> values(N, 0);
        std::atomic<size_t> done{0};
        blb::parallel_for(
                pool, N,
                [&](size_t i) {
                    values[i] = (int) (i * 3 + 1);
                    done.fetch_add(1, std::memory_order_relaxed);
                },
                16);
        CHECK(done.load() == N);
        bool allMatch = true;
        for (size_t i = 0; i < N; i++) {
            if (values[i] != (int) (i * 3 + 1)) {
                allMatch = false;
                break;
            }
        }
        CHECK(allMatch);

        pool.trim_idle();
    }

    // Empty pool constructed and immediately destroyed (0 workers ever spawned).
    {
        blb::thread_pool emptyPool(8);
        CHECK(emptyPool.size() == 8);
        emptyPool.trim_idle();
    }

    blb::thread_pool::trim_all_idle();

    if (failures == 0) {
        std::printf("thread_pool tests OK\n");
    }
    return failures == 0 ? 0 : 1;
}
