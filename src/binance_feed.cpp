#include "binance_feed.h"
#include "json_utils.h"
#include <iostream>

namespace futures_arb {

BinanceFeed::BinanceFeed() {
    // Combined stream: 5 pair + XAGUSDT (test icin)
    std::string url = "wss://fstream.binance.com/stream?streams=";
    url += "btcusdt@bookTicker/";
    url += "ethusdt@bookTicker/";
    url += "solusdt@bookTicker/";
    url += "xrpusdt@bookTicker/";
    url += "dogeusdt@bookTicker/";
    url += "xagusdt@bookTicker";

    ws_.setUrl(url);
    ws_.setPingInterval(30);
    ws_.setMinWaitBetweenReconnectionRetries(1000);
    ws_.enableAutomaticReconnection();
}

bool BinanceFeed::parse_ticker(const std::string& json, Ticker& out) {
    std::string symbol;
    if (!json_extract_str(json, "s", symbol)) return false;

    Pair p = string_to_pair(symbol);
    if (p == Pair::COUNT) return false;

    double bid_price, bid_qty, ask_price, ask_qty;
    uint64_t server_ts;

    if (!json_extract_double(json, "b", bid_price)) return false;
    if (!json_extract_double(json, "B", bid_qty))   return false;
    if (!json_extract_double(json, "a", ask_price)) return false;
    if (!json_extract_double(json, "A", ask_qty))   return false;
    if (!json_extract_u64(json, "T", server_ts)) return false;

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

void BinanceFeed::on_message(const std::string& msg) {
    Ticker t;
    if (parse_ticker(msg, t)) {
        emit(t);
    }
}

void BinanceFeed::start() {
    running_ = true;

    ws_.setOnMessageCallback([this](const ix::WebSocketMessagePtr& msg) {
        if (!running_) return;

        switch (msg->type) {
            case ix::WebSocketMessageType::Message:
                on_message(msg->str);
                break;
            case ix::WebSocketMessageType::Open:
                std::cout << "[Binance] Connected\n";
                break;
            case ix::WebSocketMessageType::Close:
                std::cout << "[Binance] Disconnected\n";
                break;
            case ix::WebSocketMessageType::Error:
                std::cerr << "[Binance] Error: " << msg->errorInfo.reason << "\n";
                break;
            default:
                break;
        }
    });

    ws_.start();
    std::cout << "[Binance] Connecting to futures book ticker stream...\n";
}

void BinanceFeed::stop() {
    running_ = false;
    ws_.stop();
    std::cout << "[Binance] Stopped\n";
}

} // namespace futures_arb
