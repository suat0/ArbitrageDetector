#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <chrono>

namespace futures_arb {

enum class Exchange : uint8_t {
    Binance,
    GateIO
};

enum class Pair : uint8_t {
    BTCUSDT,
    ETHUSDT,
    SOLUSDT,
    XRPUSDT,
    DOGEUSDT,
    XAGUSDT,   // test dosyasındaki pair
    COUNT
};

enum class Side : uint8_t {
    BUY,
    SELL
};

inline const char* pair_to_string(Pair p) {
    switch (p) {
        case Pair::BTCUSDT:  return "BTCUSDT";
        case Pair::ETHUSDT:  return "ETHUSDT";
        case Pair::SOLUSDT:  return "SOLUSDT";
        case Pair::XRPUSDT:  return "XRPUSDT";
        case Pair::DOGEUSDT: return "DOGEUSDT";
        case Pair::XAGUSDT:  return "XAGUSDT";
        default:             return "UNKNOWN";
    }
}

inline Pair string_to_pair(std::string_view s) {
    if (s == "BTCUSDT"  || s == "BTC_USDT")  return Pair::BTCUSDT;
    if (s == "ETHUSDT"  || s == "ETH_USDT")  return Pair::ETHUSDT;
    if (s == "SOLUSDT"  || s == "SOL_USDT")  return Pair::SOLUSDT;
    if (s == "XRPUSDT"  || s == "XRP_USDT")  return Pair::XRPUSDT;
    if (s == "DOGEUSDT" || s == "DOGE_USDT") return Pair::DOGEUSDT;
    if (s == "XAGUSDT"  || s == "XAG_USDT")  return Pair::XAGUSDT;
    return Pair::COUNT;
}

inline const char* pair_to_gateio_contract(Pair p) {
    switch (p) {
        case Pair::BTCUSDT:  return "BTC_USDT";
        case Pair::ETHUSDT:  return "ETH_USDT";
        case Pair::SOLUSDT:  return "SOL_USDT";
        case Pair::XRPUSDT:  return "XRP_USDT";
        case Pair::DOGEUSDT: return "DOGE_USDT";
        case Pair::XAGUSDT:  return "XAG_USDT";
        default:             return "";
    }
}

inline const char* pair_to_binance_stream(Pair p) {
    switch (p) {
        case Pair::BTCUSDT:  return "btcusdt";
        case Pair::ETHUSDT:  return "ethusdt";
        case Pair::SOLUSDT:  return "solusdt";
        case Pair::XRPUSDT:  return "xrpusdt";
        case Pair::DOGEUSDT: return "dogeusdt";
        case Pair::XAGUSDT:  return "xagusdt";
        default:             return "";
    }
}

constexpr double TAKER_FEE = 0.00005;

struct Ticker {
    Pair pair;
    Exchange exchange;
    double bid_price  = 0.0;
    double bid_qty    = 0.0;
    double ask_price  = 0.0;
    double ask_qty    = 0.0;
    uint64_t server_ts = 0;
    uint64_t local_ts  = 0;
};

inline uint64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
}

} // namespace futures_arb
