#include "file_feed.h"
#include "json_utils.h"
#include <fstream>
#include <iostream>

namespace futures_arb {

FileFeed::FileFeed(const std::string& filepath, const MultiplierMap& gateio_multipliers)
    : filepath_(filepath), multipliers_(gateio_multipliers) {}

bool FileFeed::parse_binance(const std::string& line, Ticker& out) {
    std::string symbol;
    if (!json_extract_str(line, "s", symbol)) return false;
    Pair p = string_to_pair(symbol);
    if (p == Pair::COUNT) return false;

    double bid_price, bid_qty, ask_price, ask_qty;
    uint64_t server_ts;
    if (!json_extract_double(line, "b", bid_price)) return false;
    if (!json_extract_double(line, "B", bid_qty))   return false;
    if (!json_extract_double(line, "a", ask_price)) return false;
    if (!json_extract_double(line, "A", ask_qty))   return false;
    if (!json_extract_u64(line, "T", server_ts)) return false;

    out.pair = p;
    out.exchange = Exchange::Binance;
    out.bid_price = bid_price;
    out.bid_qty = bid_qty;
    out.ask_price = ask_price;
    out.ask_qty = ask_qty;
    out.server_ts = server_ts;
    out.local_ts = now_ns();
    return true;
}

bool FileFeed::parse_gateio(const std::string& line, Ticker& out) {
    std::string symbol;
    if (!json_extract_str(line, "s", symbol)) return false;
    Pair p = string_to_pair(symbol);
    if (p == Pair::COUNT) return false;

    double bid_price, bid_qty_raw, ask_price, ask_qty_raw;
    uint64_t server_ts;
    if (!json_extract_double(line, "b", bid_price))  return false;
    if (!json_extract_double(line, "B", bid_qty_raw)) return false;
    if (!json_extract_double(line, "a", ask_price))  return false;
    if (!json_extract_double(line, "A", ask_qty_raw)) return false;
    if (!json_extract_u64(line, "t", server_ts))  return false;

    double multiplier = 1.0;
    auto it = multipliers_.find(symbol);
    if (it != multipliers_.end()) multiplier = it->second;

    out.pair = p;
    out.exchange = Exchange::GateIO;
    out.bid_price = bid_price;
    out.bid_qty = bid_qty_raw * multiplier;
    out.ask_price = ask_price;
    out.ask_qty = ask_qty_raw * multiplier;
    out.server_ts = server_ts;
    out.local_ts = now_ns();
    return true;
}

void FileFeed::start() {
    running_ = true;
    std::ifstream file(filepath_);
    if (!file.is_open()) {
        std::cerr << "ERROR: Cannot open " << filepath_ << "\n";
        return;
    }

    std::string line;
    uint64_t count = 0, parsed = 0, errors = 0;

    while (running_ && std::getline(file, line)) {
        if (line.empty()) continue;
        count++;

        Ticker ticker;
        bool ok = false;

        // JSON parse latency olcumu
        uint64_t parse_start = now_ns();

        if (line.find("binance_futures") != std::string::npos) {
            ok = parse_binance(line, ticker);
        } else if (line.find("gateio_futures") != std::string::npos) {
            ok = parse_gateio(line, ticker);
        }

        latency_.json_parse_ns.push_back(now_ns() - parse_start);

        if (ok) { parsed++; emit(ticker); }
        else { errors++; }
    }

    std::cout << "FileFeed complete: " << count << " lines, "
              << parsed << " parsed, " << errors << " errors\n";
}

void FileFeed::stop() { running_ = false; }

} // namespace futures_arb
