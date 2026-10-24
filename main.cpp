#include "marker.hpp"

void print_array(SharedContext& ctx) {
    std::lock_guard<std::mutex> lock(ctx.array_mtx);
    std::cout << "Массив: [ ";
    for (int val : ctx.shared_array) {
        std::cout << val << " ";
    }
    std::cout << "]\n";
}

int main() {
    int array_size = 0;
    std::cout << "Введите размерность массива: ";
    std::cin >> array_size;
    if (array_size <= 0) return 1;

    int num_markers = 0;
    std::cout << "Введите количество потоков marker: ";
    std::cin >> num_markers;
    if (num_markers <= 0) return 1;

    SharedContext ctx;
    ctx.shared_array.assign(array_size, 0);
    ctx.active_markers = num_markers;

    std::vector<MarkerControl*> controls(num_markers);
    std::vector<std::thread> threads;

    for (int i = 0; i < num_markers; ++i) {
        controls[i] = new MarkerControl();
        controls[i]->id = i + 1;
        threads.emplace_back(marker_thread, controls[i], std::ref(ctx));
    }

    for (int i = 0; i < num_markers; ++i) {
        std::lock_guard<std::mutex> lock(controls[i]->mtx);
        controls[i]->state = MarkerState::RUNNING;
        controls[i]->cv.notify_one();
    }

    while (ctx.active_markers > 0) {
        {
            std::unique_lock<std::mutex> s_lock(ctx.sync_mtx);
            ctx.main_cv.wait(s_lock, [&ctx] { return ctx.stuck_count == ctx.active_markers; });
        }

        print_array(ctx);

        int target_id = 0;
        while (true) {
            std::cout << "Введите порядковый номер потока marker для завершения (1-" << num_markers << "): ";
            std::cin >> target_id;
            if (target_id >= 1 && target_id <= num_markers &&
                controls[target_id - 1]->state != MarkerState::FINISHED) {
                break;
            }
        }

        int idx = target_id - 1;
        {
            std::lock_guard<std::mutex> lock(controls[idx]->mtx);
            controls[idx]->state = MarkerState::TERMINATE;
            controls[idx]->cv.notify_one();
        }

        if (threads[idx].joinable()) {
            threads[idx].join();
        }

        {
            std::lock_guard<std::mutex> s_lock(ctx.sync_mtx);
            ctx.active_markers--;
            ctx.stuck_count = 0;
        }

        print_array(ctx);

        for (int i = 0; i < num_markers; ++i) {
            if (controls[i]->state != MarkerState::FINISHED) {
                std::lock_guard<std::mutex> lock(controls[i]->mtx);
                controls[i]->state = MarkerState::CONTINUE;
                controls[i]->cv.notify_one();
            }
        }
    }

    for (int i = 0; i < num_markers; ++i) delete controls[i];
    return 0;
}
