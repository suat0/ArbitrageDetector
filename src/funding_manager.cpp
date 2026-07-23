#include "funding_manager.h"
#include "json_utils.h"
#include <httplib.h>
#include <iostream>

namespace futures_arb {

FundingManager::FundingManager() {}

FundingManager::~FundingManager() {
    stop();
}

std::string FundingManager::make_key(Pair pair, Exchange exchange) const {
    return std::string(pair_to_string(pair)) + "_"
         + (exchange == Exchange::Binance ? "binance" : "gateio");
}

void FundingManager::start() {
    running_ = true;
    fetch_thread_ = std::thread(&FundingManager::fetch_loop, this);
    std::cout << "[FundingManager] Started\n";
}

void FundingManager::stop() {
    running_ = false;
    if (fetch_thread_.joinable()) {
        fetch_thread_.join();
    }
    std::cout << "[FundingManager] Stopped\n";
}

void FundingManager::fetch_loop() {
    while (running_) {
        fetch_binance_funding();
        fetch_gateio_funding();

        // FETCH_INTERVAL_SEC bekle ama running_ kontrolu yap
        for (int i = 0; i < FETCH_INTERVAL_SEC * 10 && running_; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void FundingManager::fetch_binance_funding() {
    try {
        httplib::SSLClient cli("fapi.binance.com");
        cli.set_connection_timeout(5);
        cli.set_read_timeout(5);

        // Her pair icin premiumIndex cek
        Pair pairs[] = {Pair::BTCUSDT, Pair::ETHUSDT, Pair::SOLUSDT,
                        Pair::XRPUSDT, Pair::DOGEUSDT, Pair::XAGUSDT};

        for (auto p : pairs) {
            std::string path = "/fapi/v1/premiumIndex?symbol=";
            path += pair_to_string(p);

            auto res = cli.Get(path);
            if (!res || res->status != 200) continue;

            double rate = 0;
            uint64_t next_ts = 0;

            json_extract_double(res->body, "lastFundingRate", rate);
            json_extract_u64(res->body, "nextFundingTime", next_ts);

            std::lock_guard<std::mutex> lock(mtx_);
            auto key = make_key(p, Exchange::Binance);
            funding_data_[key] = {rate, next_ts, now_ns() / 1'000'000};
        }
    } catch (const std::exception& e) {
        std::cerr << "[FundingManager] Binance fetch error: " << e.what() << "\n";
    }
}

void FundingManager::fetch_gateio_funding() {
    try {
        httplib::SSLClient cli("api.gateio.ws");
        cli.set_connection_timeout(5);
        cli.set_read_timeout(5);

        Pair pairs[] = {Pair::BTCUSDT, Pair::ETHUSDT, Pair::SOLUSDT,
                        Pair::XRPUSDT, Pair::DOGEUSDT, Pair::XAGUSDT};

        for (auto p : pairs) {
            std::string path = "/api/v4/futures/usdt/contracts/";
            path += pair_to_gateio_contract(p);

            auto res = cli.Get(path);
            if (!res || res->status != 200) continue;

            double rate = 0;
            uint64_t next_ts = 0;

            json_extract_double(res->body, "funding_rate", rate);
            json_extract_u64(res->body, "funding_next_apply", next_ts);
            // GateIO next_apply saniye cinsinden, ms'ye cevir
            next_ts *= 1000;

            std::lock_guard<std::mutex> lock(mtx_);
            auto key = make_key(p, Exchange::GateIO);
            funding_data_[key] = {rate, next_ts, now_ns() / 1'000'000};
        }
    } catch (const std::exception& e) {
        std::cerr << "[FundingManager] GateIO fetch error: " << e.what() << "\n";
    }
}

FundingInfo FundingManager::get_funding(Pair pair, Exchange exchange) const {
    std::lock_guard<std::mutex> lock(mtx_);
    auto it = funding_data_.find(make_key(pair, exchange));
    if (it != funding_data_.end()) return it->second;
    return {};
}

bool FundingManager::should_close_before_funding(
    Pair pair, Exchange exchange,
    double position_value, uint64_t current_ts) const
{
    auto info = get_funding(pair, exchange);
    if (info.next_funding_ts == 0) return false;

    // Funding'e yakin miyiz?
    if (current_ts + FUNDING_CLOSE_WINDOW_MS < info.next_funding_ts) {
        return false; // henuz erken
    }

    // Funding maliyeti
    double cost = std::abs(info.rate) * position_value;
    // Kapatma maliyeti (taker fee x 2 taraf)
    double close_cost = position_value * TAKER_FEE * 2;

    return cost > close_cost;
}

double FundingManager::funding_impact(Pair pair, Exchange exchange,
                                       Side side, double position_value) const {
    auto info = get_funding(pair, exchange);
    // Long: rate pozitifse odersin (negatif impact)
    // Short: rate pozitifse alirsin (pozitif impact)
    if (side == Side::BUY) {
        return -info.rate * position_value;
    } else {
        return info.rate * position_value;
    }
}

void FundingManager::print_rates() const {
    std::lock_guard<std::mutex> lock(mtx_);
    std::cout << "\n--- Current Funding Rates ---\n";
    for (const auto& [key, info] : funding_data_) {
        std::cout << key << ": rate=" << info.rate * 100 << "%"
                  << "  next_funding=" << info.next_funding_ts << "\n";
    }
}

} // namespace futures_arb
