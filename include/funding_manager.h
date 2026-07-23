#pragma once

#include "types.h"
#include <unordered_map>
#include <string>
#include <mutex>
#include <thread>
#include <atomic>

namespace futures_arb {

struct FundingInfo {
    double rate = 0.0;            // current funding rate
    uint64_t next_funding_ts = 0; // next funding time (ms)
    uint64_t last_updated = 0;    // when we last fetched
};

class FundingManager {
public:
    FundingManager();
    ~FundingManager();

    // Arka planda periyodik fetch baslat
    void start();
    void stop();

    // Bir pair icin funding bilgisi al
    FundingInfo get_funding(Pair pair, Exchange exchange) const;

    // Pozisyonu funding'den once kapatmali mi?
    // true: funding maliyeti > kapatma maliyeti
    bool should_close_before_funding(Pair pair, Exchange exchange,
                                      double position_value,
                                      uint64_t current_ts) const;

    // Funding'in PnL etkisi (pozitif = lehine, negatif = aleyhine)
    // long pozisyon: -rate * position_value (pozitif rate = long oeder)
    // short pozisyon: +rate * position_value
    double funding_impact(Pair pair, Exchange exchange,
                          Side side, double position_value) const;

    void print_rates() const;

private:
    void fetch_loop();
    void fetch_binance_funding();
    void fetch_gateio_funding();

    // pair_exchange key: "BTCUSDT_binance"
    std::string make_key(Pair pair, Exchange exchange) const;

    mutable std::mutex mtx_;
    std::unordered_map<std::string, FundingInfo> funding_data_;

    std::thread fetch_thread_;
    std::atomic<bool> running_{false};

    static constexpr int FETCH_INTERVAL_SEC = 30;
    // Funding'den 60 saniye once kapatma karari ver
    static constexpr uint64_t FUNDING_CLOSE_WINDOW_MS = 60000;
};

} // namespace futures_arb
