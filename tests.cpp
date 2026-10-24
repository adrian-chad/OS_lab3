#include <gtest/gtest.h>
#include <algorithm>
#include "marker.hpp"

TEST(MarkerThreadTest, SingleThreadMarksAndCleansUp) {
    SharedContext ctx;
    ctx.shared_array.assign(5, 0);
    ctx.active_markers = 1;
    ctx.silent = true;

    MarkerControl ctrl;
    ctrl.id = 1;

    std::thread t(marker_thread, &ctrl, std::ref(ctx));

    {
        std::lock_guard<std::mutex> lock(ctrl.mtx);
        ctrl.state = MarkerState::RUNNING;
        ctrl.cv.notify_one();
    }

    {
        std::unique_lock<std::mutex> lock(ctx.sync_mtx);
        ctx.main_cv.wait(lock, [&ctx] { return ctx.stuck_count == 1; });
    }

    int ones_count = std::count(ctx.shared_array.begin(), ctx.shared_array.end(), 1);
    int zeros_count = std::count(ctx.shared_array.begin(), ctx.shared_array.end(), 0);
    EXPECT_GT(ones_count, 0);
    EXPECT_EQ(ones_count + zeros_count, 5);

    {
        std::lock_guard<std::mutex> lock(ctrl.mtx);
        ctrl.state = MarkerState::TERMINATE;
        ctrl.cv.notify_one();
    }
    t.join();

    EXPECT_EQ(ctrl.state, MarkerState::FINISHED);
    EXPECT_EQ(std::count(ctx.shared_array.begin(), ctx.shared_array.end(), 0), 5);
}

TEST(MarkerThreadTest, RemainingThreadClaimsFreedCells) {
    SharedContext ctx;
    ctx.shared_array.assign(1, 0);
    ctx.active_markers = 2;
    ctx.silent = true;

    std::vector<MarkerControl> controls(2);
    controls[0].id = 1;
    controls[1].id = 2;

    std::thread t1(marker_thread, &controls[0], std::ref(ctx));
    std::thread t2(marker_thread, &controls[1], std::ref(ctx));

    for (int i = 0; i < 2; ++i) {
        std::lock_guard<std::mutex> lock(controls[i].mtx);
        controls[i].state = MarkerState::RUNNING;
        controls[i].cv.notify_one();
    }

    {
        std::unique_lock<std::mutex> lock(ctx.sync_mtx);
        ctx.main_cv.wait(lock, [&ctx] { return ctx.stuck_count == 2; });
    }

    int winner_idx = ctx.shared_array[0] - 1;
    int loser_idx = 1 - winner_idx;

    {
        std::lock_guard<std::mutex> lock(controls[winner_idx].mtx);
        controls[winner_idx].state = MarkerState::TERMINATE;
        controls[winner_idx].cv.notify_one();
    }
    if (winner_idx == 0) t1.join(); else t2.join();

    EXPECT_EQ(ctx.shared_array[0], 0);

    {
        std::lock_guard<std::mutex> lock(ctx.sync_mtx);
        ctx.active_markers = 1;
        ctx.stuck_count = 0;
    }

    {
        std::lock_guard<std::mutex> lock(controls[loser_idx].mtx);
        controls[loser_idx].state = MarkerState::CONTINUE;
        controls[loser_idx].cv.notify_one();
    }

    {
        std::unique_lock<std::mutex> lock(ctx.sync_mtx);
        ctx.main_cv.wait(lock, [&ctx] { return ctx.stuck_count == 1; });
    }

    EXPECT_EQ(ctx.shared_array[0], controls[loser_idx].id);

    {
        std::lock_guard<std::mutex> lock(controls[loser_idx].mtx);
        controls[loser_idx].state = MarkerState::TERMINATE;
        controls[loser_idx].cv.notify_one();
    }
    if (loser_idx == 0) t1.join(); else t2.join();

    EXPECT_EQ(ctx.shared_array[0], 0);
}

TEST(MarkerThreadTest, MultipleThreadsFullLifecycle) {
    const int array_size = 10;
    const int num_markers = 4;

    SharedContext ctx;
    ctx.shared_array.assign(array_size, 0);
    ctx.active_markers = num_markers;
    ctx.silent = true;

    std::vector<MarkerControl> controls(num_markers);
    std::vector<std::thread> threads;

    for (int i = 0; i < num_markers; ++i) {
        controls[i].id = i + 1;
        threads.emplace_back(marker_thread, &controls[i], std::ref(ctx));
    }

    for (int i = 0; i < num_markers; ++i) {
        std::lock_guard<std::mutex> lock(controls[i].mtx);
        controls[i].state = MarkerState::RUNNING;
        controls[i].cv.notify_one();
    }

    for (int target_idx = 0; target_idx < num_markers; ++target_idx) {
        {
            std::unique_lock<std::mutex> lock(ctx.sync_mtx);
            ctx.main_cv.wait(lock, [&ctx] { return ctx.stuck_count == ctx.active_markers; });
        }

        for (int finished_idx = 0; finished_idx < target_idx; ++finished_idx) {
            EXPECT_EQ(std::count(ctx.shared_array.begin(), ctx.shared_array.end(), finished_idx + 1), 0);
        }

        {
            std::lock_guard<std::mutex> lock(controls[target_idx].mtx);
            controls[target_idx].state = MarkerState::TERMINATE;
            controls[target_idx].cv.notify_one();
        }
        threads[target_idx].join();

        {
            std::lock_guard<std::mutex> lock(ctx.sync_mtx);
            ctx.active_markers--;
            ctx.stuck_count = 0;
        }

        for (int i = 0; i < num_markers; ++i) {
            if (controls[i].state != MarkerState::FINISHED) {
                std::lock_guard<std::mutex> lock(controls[i].mtx);
                controls[i].state = MarkerState::CONTINUE;
                controls[i].cv.notify_one();
            }
        }
    }

    EXPECT_EQ(std::count(ctx.shared_array.begin(), ctx.shared_array.end(), 0), array_size);
}
