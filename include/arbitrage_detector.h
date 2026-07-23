#pragma once

#include "types.h"
#include "position_manager.h"
#include "funding_manager.h"
#include "metrics.h"
#include <array>
#include <vector>
#include <iostream>
#include <cmath>
#include <algorithm>

namespace futures_arb {

struct ArbitrageOpportunity {
    Pair pair;
    uint64_t start_ts;
    uint64_t end_ts;
    double entry_spread;
    double peak_spread;
    double entry_qty;
    Exchange buy_exchange;
    double buy_price;
    Exchange sell_exchange;
    double sell_price;
    bool closed = false;
};

struct PairState {
    Ticker binance;
    Ticker gateio;
    bool binance_ready = false;
    bool gateio_ready  = false;
    double baseline_spread_dir1 = 0.0;
    double baseline_spread_dir2 = 0.0;
    bool baseline_initialized = false;
    uint64_t baseline_samples = 0;
    bool has_active_arb = false;
    ArbitrageOpportunity active_arb;
};

struct PairStats {
    uint64_t opportunities = 0;
    uint64_t trades = 0;
    double realized_pnl = 0.0;
    double unrealized_pnl = 0.0;
    double volume = 0.0;
    double binance_pnl = 0.0;
    double gateio_pnl = 0.0;
    std::vector<double> durations_ms;
};

struct ArbitrageStats {
    uint64_t total_checks = 0;
    uint64_t opportunities_found = 0;
    uint64_t trades_executed = 0;
    uint64_t skipped_no_balance = 0;
    uint64_t skipped_low_score = 0;
    uint64_t funding_forced_closes = 0;
    double total_realized_pnl = 0.0;
    double total_unrealized_pnl = 0.0;
    double total_funding_pnl = 0.0;
    double total_volume = 0.0;
    std::vector<ArbitrageOpportunity> all_opportunities;
    std::vector<double> opportunity_durations;
    std::array<PairStats, static_cast<int>(Pair::COUNT)> per_pair;
};

enum class RunMode {
    UNCONSTRAINED,     // Part B
    FUNDING_AWARE,     // Part C: funding fee dahil
    CONSTRAINED        // Part D: 1000 USDT + heuristik
};

class ArbitrageDetector {
public:
    ArbitrageDetector(RunMode mode = RunMode::UNCONSTRAINED,
                      FundingManager* funding_mgr = nullptr);

    void on_ticker(const Ticker& t);
    const ArbitrageStats& stats() const { return stats_; }
    const PairState& pair_state(Pair p) const {
        return pairs_[static_cast<int>(p)];
    }
    void finalize();
    void print_report() const;
    const PositionManager& positions() const { return pos_mgr_; }

    // Latency tracker erisimi
    LatencyTracker& latency() { return latency_; }

private:
    void check_arbitrage(Pair p);
    double calc_spread_dir1(const PairState& ps) const;
    double calc_spread_dir2(const PairState& ps) const;
    void update_baseline(PairState& ps, double spread1, double spread2);
    bool try_open_constrained(Pair p, PairState& ps,
                               Exchange buy_exch, double buy_price,
                               Exchange sell_exch, double sell_price,
                               double raw_qty, double spread);
    void check_funding_close(Pair p, PairState& ps);

    static constexpr double EMA_ALPHA = 0.001;
    static constexpr uint64_t WARMUP_MESSAGES = 1000;
    static constexpr double MIN_SCORE = 0.01;
    static constexpr uint64_t MAX_QUOTE_AGE_MS = 5000;

    RunMode mode_;
    std::array<PairState, static_cast<int>(Pair::COUNT)> pairs_;
    ArbitrageStats stats_;
    PositionManager pos_mgr_;
    FundingManager* funding_mgr_ = nullptr; // nullable, Part C icin
    LatencyTracker latency_;
};

} // namespace futures_arb
