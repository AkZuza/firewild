#include "sim/thread_sim.h"

#include <algorithm>

#include "sim/spread.h"

namespace fw {

ThreadedSimulation::ThreadedSimulation(int threads) {
    int hw = static_cast<int>(std::thread::hardware_concurrency());
    m_threads = threads > 0 ? threads : std::max(1, hw);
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
        for (int i = lo; i < hi; ++i)
            step_cell(*m_grid, *m_params, i % W, i / W, m_outState, m_outFuel);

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

} // namespace fw
