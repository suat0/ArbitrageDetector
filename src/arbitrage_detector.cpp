#include "arbitrage_detector.h"
#include <iomanip>

namespace futures_arb {

static const char* exchange_name(Exchange e) {
    return (e == Exchange::Binance) ? "Binance" : "GateIO";
}

static const char* side_name(Side s) {
    return (s == Side::BUY) ? "BUY" : "SELL";
}

ArbitrageDetector::ArbitrageDetector(RunMode mode, FundingManager* funding_mgr)
    : mode_(mode), funding_mgr_(funding_mgr) {
    pairs_.fill(PairState{});
}

void ArbitrageDetector::on_ticker(const Ticker& t) {
    if (t.pair == Pair::COUNT) return;

    uint64_t e2e_start = now_ns();

    auto& ps = pairs_[static_cast<int>(t.pair)];

    if (t.exchange == Exchange::Binance) {
        ps.binance = t;
        ps.binance_ready = true;
    } else {
        ps.gateio = t;
        ps.gateio_ready = true;
    }

    if (ps.binance_ready && ps.gateio_ready) {
        // Stale quote check: iki borsanin timestamp farki cok buyukse trade acma
        uint64_t ts_diff = (ps.binance.server_ts > ps.gateio.server_ts)
            ? ps.binance.server_ts - ps.gateio.server_ts
            : ps.gateio.server_ts - ps.binance.server_ts;

        if (ts_diff <= MAX_QUOTE_AGE_MS) {
            ScopeTimer timer(latency_.arb_check_ns);
            check_arbitrage(t.pair);
        }
    }

    latency_.end_to_end_ns.push_back(now_ns() - e2e_start);
}

double ArbitrageDetector::calc_spread_dir1(const PairState& ps) const {
    return ps.binance.bid_price * (1.0 - TAKER_FEE)
         - ps.gateio.ask_price  * (1.0 + TAKER_FEE);
}

double ArbitrageDetector::calc_spread_dir2(const PairState& ps) const {
    return ps.gateio.bid_price  * (1.0 - TAKER_FEE)
         - ps.binance.ask_price * (1.0 + TAKER_FEE);
}

void ArbitrageDetector::update_baseline(PairState& ps, double spread1, double spread2) {
    ps.baseline_samples++;
    if (!ps.baseline_initialized) {
        ps.baseline_spread_dir1 = spread1;
        ps.baseline_spread_dir2 = spread2;
        ps.baseline_initialized = true;
    } else {
        ps.baseline_spread_dir1 = EMA_ALPHA * spread1 + (1.0 - EMA_ALPHA) * ps.baseline_spread_dir1;
        ps.baseline_spread_dir2 = EMA_ALPHA * spread2 + (1.0 - EMA_ALPHA) * ps.baseline_spread_dir2;
    }
}

void ArbitrageDetector::check_funding_close(Pair p, PairState& ps) {
    if (!funding_mgr_ || !ps.has_active_arb) return;

    auto& arb = ps.active_arb;
    uint64_t current_ts = std::max(ps.binance.server_ts, ps.gateio.server_ts);

    double buy_value = arb.entry_qty * arb.buy_price;
    double sell_value = arb.entry_qty * arb.sell_price;

    bool close_buy = funding_mgr_->should_close_before_funding(
        p, arb.buy_exchange, buy_value, current_ts);
    bool close_sell = funding_mgr_->should_close_before_funding(
        p, arb.sell_exchange, sell_value, current_ts);

    if (close_buy || close_sell) {
        arb.end_ts = current_ts;
        arb.closed = true;

        double binance_pnl = 0.0, gateio_pnl = 0.0;
        bool is_dir1 = (arb.buy_exchange == Exchange::GateIO);

        if (mode_ == RunMode::CONSTRAINED || mode_ == RunMode::FUNDING_AWARE) {
            if (is_dir1) {
                binance_pnl = pos_mgr_.close_position(p, Exchange::Binance, ps.binance.ask_price);
                gateio_pnl = pos_mgr_.close_position(p, Exchange::GateIO, ps.gateio.bid_price);
            } else {
                gateio_pnl = pos_mgr_.close_position(p, Exchange::GateIO, ps.gateio.ask_price);
                binance_pnl = pos_mgr_.close_position(p, Exchange::Binance, ps.binance.bid_price);
            }
        } else {
            if (is_dir1) {
                binance_pnl = arb.entry_qty *
                    (arb.sell_price * (1.0 - TAKER_FEE) - ps.binance.ask_price * (1.0 + TAKER_FEE));
                gateio_pnl = arb.entry_qty *
                    (ps.gateio.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
            } else {
                gateio_pnl = arb.entry_qty *
                    (arb.sell_price * (1.0 - TAKER_FEE) - ps.gateio.ask_price * (1.0 + TAKER_FEE));
                binance_pnl = arb.entry_qty *
                    (ps.binance.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
            }
        }

        double pnl = binance_pnl + gateio_pnl;
        stats_.total_realized_pnl += pnl;
        stats_.funding_forced_closes++;
        double volume = arb.entry_qty * (arb.buy_price + arb.sell_price);
        stats_.total_volume += volume;

        double duration_ms = static_cast<double>(arb.end_ts - arb.start_ts);
        stats_.opportunity_durations.push_back(duration_ms);
        stats_.all_opportunities.push_back(arb);

        auto& pair_s = stats_.per_pair[static_cast<int>(p)];
        pair_s.realized_pnl += pnl;
        pair_s.binance_pnl += binance_pnl;
        pair_s.gateio_pnl += gateio_pnl;
        pair_s.volume += volume;
        pair_s.durations_ms.push_back(duration_ms);

        // Close output in required format
        Exchange close_buy_exch = is_dir1 ? Exchange::Binance : Exchange::GateIO;
        double close_buy_price = is_dir1 ? ps.binance.ask_price : ps.gateio.ask_price;
        Exchange close_sell_exch = is_dir1 ? Exchange::GateIO : Exchange::Binance;
        double close_sell_price = is_dir1 ? ps.gateio.bid_price : ps.binance.bid_price;

        std::cout << "CLOSE: Binance, "
                  << (close_buy_exch == Exchange::Binance ? "BUY" : "SELL") << ", "
                  << (close_buy_exch == Exchange::Binance ? close_buy_price : close_sell_price) << ", "
                  << arb.entry_qty << ", GateIO, "
                  << (close_sell_exch == Exchange::GateIO ? "SELL" : "BUY") << ", "
                  << (close_sell_exch == Exchange::GateIO ? close_sell_price : close_buy_price) << ", "
                  << arb.entry_qty
                  << " [FUNDING_CLOSE PnL=" << pnl << "]\n";

        ps.has_active_arb = false;
    }
}

bool ArbitrageDetector::try_open_constrained(
    Pair p, PairState& ps,
    Exchange buy_exch, double buy_price,
    Exchange sell_exch, double sell_price,
    double raw_qty, double spread)
{
    double max_buy_qty = pos_mgr_.max_qty(buy_exch, buy_price);
    double max_sell_qty = pos_mgr_.max_qty(sell_exch, sell_price);
    double qty = std::min({raw_qty, max_buy_qty, max_sell_qty});

    if (qty * buy_price < 5.0 || qty * sell_price < 5.0) {
        stats_.skipped_no_balance++;
        return false;
    }

    double baseline = (buy_exch == Exchange::GateIO)
        ? ps.baseline_spread_dir1 : ps.baseline_spread_dir2;
    double avg_duration = stats_.opportunity_durations.empty() ? 100.0
        : stats_.opportunity_durations.back();

    double score = pos_mgr_.score_opportunity(spread, baseline, qty, avg_duration);

    if (mode_ == RunMode::FUNDING_AWARE && funding_mgr_) {
        double buy_funding = funding_mgr_->funding_impact(
            p, buy_exch, Side::BUY, qty * buy_price);
        double sell_funding = funding_mgr_->funding_impact(
            p, sell_exch, Side::SELL, qty * sell_price);
        score += (buy_funding + sell_funding) * 10;
    }
    if (mode_ == RunMode::CONSTRAINED && funding_mgr_) {
        double buy_funding = funding_mgr_->funding_impact(
            p, buy_exch, Side::BUY, qty * buy_price);
        double sell_funding = funding_mgr_->funding_impact(
            p, sell_exch, Side::SELL, qty * sell_price);
        score += (buy_funding + sell_funding) * 10;
    }

    if (score < MIN_SCORE) {
        stats_.skipped_low_score++;
        return false;
    }

    pos_mgr_.open_position(p, buy_exch, Side::BUY, qty, buy_price);
    pos_mgr_.open_position(p, sell_exch, Side::SELL, qty, sell_price);

    stats_.opportunities_found++;
    stats_.trades_executed++;

    auto& pair_s = stats_.per_pair[static_cast<int>(p)];
    pair_s.opportunities++;
    pair_s.trades++;

    ArbitrageOpportunity arb{};
    arb.pair = p;
    arb.start_ts = std::max(ps.binance.server_ts, ps.gateio.server_ts);
    arb.entry_spread = spread;
    arb.peak_spread = spread;
    arb.entry_qty = qty;
    arb.buy_exchange = buy_exch;
    arb.buy_price = buy_price;
    arb.sell_exchange = sell_exch;
    arb.sell_price = sell_price;

    ps.has_active_arb = true;
    ps.active_arb = arb;

    // Output in required format: "Binance, <side>, <price>, <qty>, GateIO, <side>, <price>, <qty>"
    double binance_price = (sell_exch == Exchange::Binance) ? sell_price : buy_price;
    const char* binance_side = (sell_exch == Exchange::Binance) ? "SELL" : "BUY";
    double gateio_price = (sell_exch == Exchange::GateIO) ? sell_price : buy_price;
    const char* gateio_side = (sell_exch == Exchange::GateIO) ? "SELL" : "BUY";

    std::cout << "OPEN:  Binance, " << binance_side << ", " << binance_price
              << ", " << qty << ", GateIO, " << gateio_side << ", " << gateio_price
              << ", " << qty << " [score=" << score << "]\n";

    return true;
}

void ArbitrageDetector::check_arbitrage(Pair p) {
    auto& ps = pairs_[static_cast<int>(p)];
    stats_.total_checks++;

    double spread1 = calc_spread_dir1(ps);
    double spread2 = calc_spread_dir2(ps);
    update_baseline(ps, spread1, spread2);

    if (ps.baseline_samples < WARMUP_MESSAGES) return;

    if (mode_ == RunMode::FUNDING_AWARE || mode_ == RunMode::CONSTRAINED) {
        check_funding_close(p, ps);
    }

    // Active position: check for close
    if (ps.has_active_arb) {
        auto& arb = ps.active_arb;
        bool is_dir1 = (arb.buy_exchange == Exchange::GateIO);
        double close_spread = is_dir1 ? spread2 : spread1;
        double current_spread = is_dir1 ? spread1 : spread2;
        arb.peak_spread = std::max(arb.peak_spread, current_spread);

        if (close_spread > 0) {
            uint64_t current_ts = std::max(ps.binance.server_ts, ps.gateio.server_ts);
            arb.end_ts = current_ts;
            arb.closed = true;

            double binance_pnl = 0.0, gateio_pnl = 0.0;

            if (mode_ == RunMode::CONSTRAINED || mode_ == RunMode::FUNDING_AWARE) {
                if (is_dir1) {
                    binance_pnl = pos_mgr_.close_position(p, Exchange::Binance, ps.binance.ask_price);
                    gateio_pnl = pos_mgr_.close_position(p, Exchange::GateIO, ps.gateio.bid_price);
                } else {
                    gateio_pnl = pos_mgr_.close_position(p, Exchange::GateIO, ps.gateio.ask_price);
                    binance_pnl = pos_mgr_.close_position(p, Exchange::Binance, ps.binance.bid_price);
                }
            } else {
                if (is_dir1) {
                    binance_pnl = arb.entry_qty *
                        (arb.sell_price * (1.0 - TAKER_FEE) - ps.binance.ask_price * (1.0 + TAKER_FEE));
                    gateio_pnl = arb.entry_qty *
                        (ps.gateio.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
                } else {
                    gateio_pnl = arb.entry_qty *
                        (arb.sell_price * (1.0 - TAKER_FEE) - ps.gateio.ask_price * (1.0 + TAKER_FEE));
                    binance_pnl = arb.entry_qty *
                        (ps.binance.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
                }
            }

            double pnl = binance_pnl + gateio_pnl;
            stats_.total_realized_pnl += pnl;
            double volume = arb.entry_qty * (arb.buy_price + arb.sell_price);
            stats_.total_volume += volume;
            double duration_ms = static_cast<double>(arb.end_ts - arb.start_ts);
            stats_.opportunity_durations.push_back(duration_ms);
            stats_.all_opportunities.push_back(arb);

            auto& pair_s = stats_.per_pair[static_cast<int>(p)];
            pair_s.realized_pnl += pnl;
            pair_s.binance_pnl += binance_pnl;
            pair_s.gateio_pnl += gateio_pnl;
            pair_s.volume += volume;
            pair_s.durations_ms.push_back(duration_ms);

            // Close output in required format
            Exchange close_buy_exch, close_sell_exch;
            double close_buy_price, close_sell_price;
            if (is_dir1) {
                close_buy_exch = Exchange::Binance;
                close_buy_price = ps.binance.ask_price;
                close_sell_exch = Exchange::GateIO;
                close_sell_price = ps.gateio.bid_price;
            } else {
                close_buy_exch = Exchange::GateIO;
                close_buy_price = ps.gateio.ask_price;
                close_sell_exch = Exchange::Binance;
                close_sell_price = ps.binance.bid_price;
            }

            double b_price = (close_buy_exch == Exchange::Binance) ? close_buy_price : close_sell_price;
            const char* b_side = (close_buy_exch == Exchange::Binance) ? "BUY" : "SELL";
            double g_price = (close_sell_exch == Exchange::GateIO) ? close_sell_price : close_buy_price;
            const char* g_side = (close_sell_exch == Exchange::GateIO) ? "SELL" : "BUY";

            std::cout << "CLOSE: Binance, " << b_side << ", " << b_price
                      << ", " << arb.entry_qty << ", GateIO, " << g_side << ", " << g_price
                      << ", " << arb.entry_qty << " [PnL=" << pnl << "]\n";

            ps.has_active_arb = false;
        }
        return;
    }

    // Look for new arbitrage
    double excess1 = spread1 - ps.baseline_spread_dir1;
    double excess2 = spread2 - ps.baseline_spread_dir2;

    auto open_arb = [&](Exchange buy_exch, double buy_price, double buy_qty,
                        Exchange sell_exch, double sell_price, double sell_qty,
                        double spread) {
        double qty = std::min(buy_qty, sell_qty);

        if (mode_ == RunMode::CONSTRAINED || mode_ == RunMode::FUNDING_AWARE) {
            try_open_constrained(p, ps, buy_exch, buy_price,
                                 sell_exch, sell_price, qty, spread);
        } else {
            stats_.opportunities_found++;
            stats_.trades_executed++;
            uint64_t ts = std::max(ps.binance.server_ts, ps.gateio.server_ts);

            auto& pair_s = stats_.per_pair[static_cast<int>(p)];
            pair_s.opportunities++;
            pair_s.trades++;

            ArbitrageOpportunity arb{};
            arb.pair = p;
            arb.start_ts = ts;
            arb.entry_spread = spread;
            arb.peak_spread = spread;
            arb.entry_qty = qty;
            arb.buy_exchange = buy_exch;
            arb.buy_price = buy_price;
            arb.sell_exchange = sell_exch;
            arb.sell_price = sell_price;
            ps.has_active_arb = true;
            ps.active_arb = arb;

            double binance_price = (sell_exch == Exchange::Binance) ? sell_price : buy_price;
            const char* binance_side = (sell_exch == Exchange::Binance) ? "SELL" : "BUY";
            double gateio_price = (sell_exch == Exchange::GateIO) ? sell_price : buy_price;
            const char* gateio_side = (sell_exch == Exchange::GateIO) ? "SELL" : "BUY";

            std::cout << "OPEN:  Binance, " << binance_side << ", " << binance_price
                      << ", " << qty << ", GateIO, " << gateio_side << ", " << gateio_price
                      << ", " << qty << "\n";
        }
    };

    if (spread1 > 0 && excess1 > 0) {
        open_arb(Exchange::GateIO, ps.gateio.ask_price, ps.gateio.ask_qty,
                 Exchange::Binance, ps.binance.bid_price, ps.binance.bid_qty,
                 spread1);
    }
    else if (spread2 > 0 && excess2 > 0) {
        open_arb(Exchange::Binance, ps.binance.ask_price, ps.binance.ask_qty,
                 Exchange::GateIO, ps.gateio.bid_price, ps.gateio.bid_qty,
                 spread2);
    }
}

void ArbitrageDetector::finalize() {
    for (int i = 0; i < static_cast<int>(Pair::COUNT); ++i) {
        auto& ps = pairs_[i];
        if (!ps.has_active_arb) continue;

        auto& arb = ps.active_arb;
        double binance_unr = 0.0, gateio_unr = 0.0;
        bool is_dir1 = (arb.buy_exchange == Exchange::GateIO);

        if (is_dir1) {
            binance_unr = arb.entry_qty *
                (arb.sell_price * (1.0 - TAKER_FEE) - ps.binance.ask_price * (1.0 + TAKER_FEE));
            gateio_unr = arb.entry_qty *
                (ps.gateio.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
        } else {
            gateio_unr = arb.entry_qty *
                (arb.sell_price * (1.0 - TAKER_FEE) - ps.gateio.ask_price * (1.0 + TAKER_FEE));
            binance_unr = arb.entry_qty *
                (ps.binance.bid_price * (1.0 - TAKER_FEE) - arb.buy_price * (1.0 + TAKER_FEE));
        }

        double unrealized = binance_unr + gateio_unr;
        stats_.total_unrealized_pnl += unrealized;
        arb.end_ts = std::max(ps.binance.server_ts, ps.gateio.server_ts);
        stats_.all_opportunities.push_back(arb);

        auto& pair_s = stats_.per_pair[i];
        pair_s.unrealized_pnl += unrealized;
        pair_s.binance_pnl += binance_unr;
        pair_s.gateio_pnl += gateio_unr;
    }
}

void ArbitrageDetector::print_report() const {
    const char* mode_str;
    switch (mode_) {
        case RunMode::UNCONSTRAINED: mode_str = "PART B - UNCONSTRAINED"; break;
        case RunMode::FUNDING_AWARE: mode_str = "PART C - FUNDING AWARE"; break;
        case RunMode::CONSTRAINED:   mode_str = "PART D - CONSTRAINED"; break;
    }

    std::cout << "\n========================================\n";
    std::cout << "  " << mode_str << "\n";
    std::cout << "========================================\n\n";

    std::cout << "Total checks:              " << stats_.total_checks << "\n";
    std::cout << "Opportunities found:       " << stats_.opportunities_found << "\n";
    std::cout << "Trades executed:           " << stats_.trades_executed << "\n";

    if (mode_ != RunMode::UNCONSTRAINED) {
        std::cout << "Skipped (no balance):      " << stats_.skipped_no_balance << "\n";
        std::cout << "Skipped (low score):       " << stats_.skipped_low_score << "\n";
    }
    if (mode_ == RunMode::FUNDING_AWARE || mode_ == RunMode::CONSTRAINED) {
        std::cout << "Funding forced closes:     " << stats_.funding_forced_closes << "\n";
    }

    uint64_t closed = stats_.opportunity_durations.size();
    uint64_t open = stats_.opportunities_found - closed;
    std::cout << "Positions closed:          " << closed << "\n";
    std::cout << "Positions still open:      " << open << "\n";
    std::cout << "Realized PnL:              " << stats_.total_realized_pnl << " USDT\n";
    std::cout << "Unrealized PnL:            " << stats_.total_unrealized_pnl << " USDT\n";
    std::cout << "Total PnL:                 "
              << stats_.total_realized_pnl + stats_.total_unrealized_pnl << " USDT\n";
    std::cout << "Total volume:              " << stats_.total_volume << " USDT\n";

    // Per-pair breakdown
    std::cout << "\n--- Per-Pair Results ---\n";
    for (int i = 0; i < static_cast<int>(Pair::COUNT); ++i) {
        const auto& ps = stats_.per_pair[i];
        if (ps.opportunities == 0 && ps.unrealized_pnl == 0.0) continue;

        std::cout << "\n  " << pair_to_string(static_cast<Pair>(i)) << ":\n";
        std::cout << "    Opportunities:    " << ps.opportunities << "\n";
        std::cout << "    Realized PnL:     " << ps.realized_pnl << " USDT\n";
        std::cout << "    Unrealized PnL:   " << ps.unrealized_pnl << " USDT\n";
        std::cout << "    Total PnL:        " << ps.realized_pnl + ps.unrealized_pnl << " USDT\n";
        std::cout << "    Binance PnL:      " << ps.binance_pnl << " USDT\n";
        std::cout << "    GateIO PnL:       " << ps.gateio_pnl << " USDT\n";
        std::cout << "    Volume:           " << ps.volume << " USDT\n";

        if (!ps.durations_ms.empty()) {
            auto durations = ps.durations_ms;
            std::sort(durations.begin(), durations.end());
            double sum = 0;
            for (double d : durations) sum += d;
            size_t n = durations.size();

            std::cout << "    Duration (ms):    count=" << n
                      << "  mean=" << sum / n
                      << "  median=" << durations[n / 2]
                      << "  min=" << durations.front()
                      << "  max=" << durations.back() << "\n";
        }
    }

    // Aggregate duration distribution
    if (!stats_.opportunity_durations.empty()) {
        auto durations = stats_.opportunity_durations;
        std::sort(durations.begin(), durations.end());
        double sum = 0;
        for (double d : durations) sum += d;
        size_t n = durations.size();

        std::cout << "\n--- Aggregate Duration Distribution (ms) ---\n";
        std::cout << "Count:  " << n << "\n";
        std::cout << "Mean:   " << sum / n << "\n";
        std::cout << "Median: " << durations[n / 2] << "\n";
        std::cout << "P90:    " << durations[std::min(n - 1, (size_t)(n * 0.9))] << "\n";
        std::cout << "P99:    " << durations[std::min(n - 1, (size_t)(n * 0.99))] << "\n";
        std::cout << "Min:    " << durations.front() << "\n";
        std::cout << "Max:    " << durations.back() << "\n";
    }

    std::cout << "\n--- Baseline Spreads ---\n";
    for (int i = 0; i < static_cast<int>(Pair::COUNT); ++i) {
        const auto& ps = pairs_[i];
        if (!ps.baseline_initialized) continue;
        std::cout << pair_to_string(static_cast<Pair>(i))
                  << "  dir1=" << ps.baseline_spread_dir1
                  << "  dir2=" << ps.baseline_spread_dir2 << "\n";
    }

    if (mode_ != RunMode::UNCONSTRAINED) {
        pos_mgr_.print_status();
    }
}

} // namespace futures_arb
