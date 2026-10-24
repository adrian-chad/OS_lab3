#pragma once

#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <cstdlib>
#include <functional>

enum class MarkerState {
    WAITING_START,
    RUNNING,
    STUCK,
    CONTINUE,
    TERMINATE,
    FINISHED
};

struct MarkerControl {
    int id;
    MarkerState state = MarkerState::WAITING_START;
    std::mutex mtx;
    std::condition_variable cv;
};

struct SharedContext {
    std::vector<int> shared_array;
    std::mutex array_mtx;
    std::mutex sync_mtx;
    std::condition_variable main_cv;
    int stuck_count = 0;
    int active_markers = 0;
    bool silent = false;
};

inline void marker_thread(MarkerControl* ctrl, SharedContext& ctx) {
    {
        std::unique_lock<std::mutex> lock(ctrl->mtx);
        ctrl->cv.wait(lock, [ctrl] { return ctrl->state == MarkerState::RUNNING; });
    }

    std::srand(ctrl->id);

    int marked_count = 0;
    std::vector<int> marked_indices;

    while (true) {
        int r = std::rand();
        int index = r % ctx.shared_array.size();

        bool can_mark = false;
        {
            std::lock_guard<std::mutex> arr_lock(ctx.array_mtx);
            if (ctx.shared_array[index] == 0) {
                can_mark = true;
            }
        }

        if (can_mark) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

            {
                std::lock_guard<std::mutex> arr_lock(ctx.array_mtx);
                if (ctx.shared_array[index] == 0) {
                    ctx.shared_array[index] = ctrl->id;
                    marked_count++;
                    marked_indices.push_back(index);
                } else {
                    can_mark = false;
                }
            }

            if (can_mark) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
        }

        if (!ctx.silent) {
            std::lock_guard<std::mutex> arr_lock(ctx.array_mtx);
            std::cout << "[Marker " << ctrl->id << "] Невозможно продолжить. "
                      << "Помечено элементов: " << marked_count
                      << ", конфликтный индекс: " << index << "\n";
        }

        {
            std::lock_guard<std::mutex> s_lock(ctx.sync_mtx);
            ctx.stuck_count++;
            if (ctx.stuck_count == ctx.active_markers) {
                ctx.main_cv.notify_one();
            }
        }

        MarkerState decision;
        {
            std::unique_lock<std::mutex> lock(ctrl->mtx);
            ctrl->state = MarkerState::STUCK;
            ctrl->cv.wait(lock, [ctrl] {
                return ctrl->state == MarkerState::CONTINUE || ctrl->state == MarkerState::TERMINATE;
            });
            decision = ctrl->state;
        }

        if (decision == MarkerState::TERMINATE) {
            std::lock_guard<std::mutex> arr_lock(ctx.array_mtx);
            for (int idx : marked_indices) {
                ctx.shared_array[idx] = 0;
            }
            ctrl->state = MarkerState::FINISHED;
            break;
        }
    }
}
