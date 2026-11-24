#include "sim/thread_sim.h"

#include <algorithm>
#include <chrono>

#include "sim/spread.h"

namespace fw {

namespace {
double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

ThreadedSimulation::ThreadedSimulation(int threads) {
    int hw = static_cast<int>(std::thread::hardware_concurrency());
    m_threads = threads > 0 ? threads : std::max(1, hw);
    m_workerMs.assign(m_threads, 0.0);
    m_start = std::make_unique<std::barrier<>>(m_threads + 1);
    m_done  = std::make_unique<std::barrier<>>(m_threads + 1);
    m_pool.reserve(m_threads);
    for (int i = 0; i < m_threads; ++i)
        m_pool.emplace_back([this, i] { worker(i); });
}

ThreadedSimulation::~ThreadedSimulation() {
    m_stop.store(true);
    m_start->arrive_and_wait();  // release workers one last time; they then exit
    for (auto& t : m_pool)
        if (t.joinable()) t.join();
}

void ThreadedSimulation::worker(int id) {
    for (;;) {
        m_start->arrive_and_wait();
        if (m_stop.load()) return;

        const int N = m_grid->W * m_grid->H;
        const int W = m_grid->W;
        const int lo = static_cast<int>(static_cast<long long>(N) * id / m_threads);
        const int hi = static_cast<int>(static_cast<long long>(N) * (id + 1) / m_threads);
        const double t0 = now_ms();
        for (int i = lo; i < hi; ++i)
            step_cell(*m_grid, *m_params, i % W, i / W, m_outState, m_outFuel);
        m_workerMs[id] = now_ms() - t0;  // busy time for this stripe

        m_done->arrive_and_wait();
    }
}

void ThreadedSimulation::step(Grid& g, const SimParams& p) {
    m_grid = &g;
    m_params = &p;
    m_outState = g.nextState();
    m_outFuel = g.nextFuel();

    m_start->arrive_and_wait();  // workers compute their stripes
    m_done->arrive_and_wait();   // all stripes finished

    g.swap();
}

ThreadedSimulation::WorkerStats ThreadedSimulation::lastWorkerStats() const {
    WorkerStats s;
    s.workers = m_threads;
    if (m_workerMs.empty()) return s;
    double sum = 0.0;
    s.maxMs = m_workerMs[0];
    s.minMs = m_workerMs[0];
    for (double ms : m_workerMs) {
        sum += ms;
        s.maxMs = std::max(s.maxMs, ms);
        s.minMs = std::min(s.minMs, ms);
    }
    s.meanMs = sum / m_workerMs.size();
    s.imbalance = s.meanMs > 0.0 ? s.maxMs / s.meanMs : 1.0;
    return s;
}

} // namespace fw
