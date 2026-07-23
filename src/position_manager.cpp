#include "position_manager.h"
#include <algorithm>

namespace futures_arb {

PositionManager::PositionManager() {
    positions_.fill(OpenPosition{});
}

bool PositionManager::can_open(Exchange exch, double qty, double price) const {
    double notional = qty * price;
    if (notional < MIN_NOTIONAL) return false;

    const auto& acc = account(exch);
    return notional <= acc.available();
}

double PositionManager::max_qty(Exchange exch, double price) const {
    if (price <= 0) return 0;
    double max_notional = account(exch).available();
    return max_notional / price;
}

void PositionManager::open_position(Pair pair, Exchange exch, Side side,
                                     double qty, double price) {
    auto& acc = account_mut(exch);
    double notional = qty * price;

    acc.used_margin += notional;

    auto& pos = positions_[pos_index(pair, exch)];
    pos.active = true;
    pos.pair = pair;
    pos.exchange = exch;
    pos.side = side;
    pos.qty = qty;
    pos.entry_price = price;
}

double PositionManager::close_position(Pair pair, Exchange exch, double exit_price) {
    auto& pos = positions_[pos_index(pair, exch)];
    if (!pos.active) return 0.0;

    auto& acc = account_mut(exch);
    double pnl = 0.0;

    if (pos.side == Side::BUY) {
        // Long pozisyon kapatma: sat
        pnl = pos.qty * (exit_price * (1.0 - TAKER_FEE) - pos.entry_price * (1.0 + TAKER_FEE));
    } else {
        // Short pozisyon kapatma: al
        pnl = pos.qty * (pos.entry_price * (1.0 - TAKER_FEE) - exit_price * (1.0 + TAKER_FEE));
    }

    // Margin'i serbest birak + PnL ekle
    acc.used_margin -= pos.qty * pos.entry_price;
    acc.balance += pnl;

    pos = OpenPosition{}; // reset
    return pnl;
}

const OpenPosition& PositionManager::get_position(Pair pair, Exchange exch) const {
    return positions_[pos_index(pair, exch)];
}

bool PositionManager::has_open_position(Pair pair, Exchange exch) const {
    return positions_[pos_index(pair, exch)].active;
}

const ExchangeAccount& PositionManager::account(Exchange exch) const {
    return (exch == Exchange::Binance) ? binance_account_ : gateio_account_;
}

double PositionManager::score_opportunity(double spread, double baseline_spread,
                                           double available_qty, double avg_duration_ms) const {
    // Spread baseline'dan ne kadar fazla
    double excess = spread - baseline_spread;
    if (excess <= 0) return -1.0;

    // Beklenen kar = excess_spread * miktar
    double expected_profit = excess * available_qty;

    // Firsat suresi faktoru: uzun suren firsatlar daha guvenirlir
    // cok kisa (< 10ms) firsatlar yakalanmasi zor
    double duration_factor = 1.0;
    if (avg_duration_ms < 10) duration_factor = 0.3;
    else if (avg_duration_ms < 100) duration_factor = 0.7;
    else duration_factor = 1.0;

    // Spread buyuklugu faktoru: buyuk spread daha karli
    double spread_factor = std::min(excess / std::abs(baseline_spread + 1e-9), 5.0);

    return expected_profit * duration_factor * (1.0 + spread_factor);
}

void PositionManager::print_status() const {
    std::cout << "\n--- Account Status ---\n";
    std::cout << "Binance:  balance=" << binance_account_.balance
              << "  used=" << binance_account_.used_margin
              << "  available=" << binance_account_.available() << "\n";
    std::cout << "GateIO:   balance=" << gateio_account_.balance
              << "  used=" << gateio_account_.used_margin
              << "  available=" << gateio_account_.available() << "\n";

    std::cout << "\nOpen positions:\n";
    for (int i = 0; i < MAX_POSITIONS; ++i) {
        const auto& pos = positions_[i];
        if (!pos.active) continue;
        std::cout << "  " << pair_to_string(pos.pair)
                  << " @ " << (pos.exchange == Exchange::Binance ? "Binance" : "GateIO")
                  << " " << (pos.side == Side::BUY ? "LONG" : "SHORT")
                  << " qty=" << pos.qty
                  << " entry=" << pos.entry_price
                  << " notional=" << pos.notional() << "\n";
    }
}

} // namespace futures_arb
