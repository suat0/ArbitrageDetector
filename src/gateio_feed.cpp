#include "gateio_feed.h"
#include "json_utils.h"
#include <iostream>
#include <ctime>

namespace futures_arb {

GateIOFeed::GateIOFeed(const MultiplierMap& multipliers)
    : multipliers_(multipliers) {
    ws_.setUrl("wss://fx-ws.gateio.ws/v4/ws/usdt");
    ws_.setPingInterval(30);
    ws_.setMinWaitBetweenReconnectionRetries(1000);
    ws_.enableAutomaticReconnection();
}

void GateIOFeed::send_subscribe() {
    // GateIO subscribe mesaji
    auto now = std::time(nullptr);
    std::string msg = "{\"time\":" + std::to_string(now)
        + ",\"channel\":\"futures.book_ticker\""
        + ",\"event\":\"subscribe\""
        + ",\"payload\":[\"BTC_USDT\",\"ETH_USDT\",\"SOL_USDT\","
        + "\"XRP_USDT\",\"DOGE_USDT\",\"XAG_USDT\"]}";

    ws_.send(msg);
    std::cout << "[GateIO] Subscribed to book_ticker\n";
}

bool GateIOFeed::parse_ticker(const std::string& json, Ticker& out) {
    // Sadece update event'lerini isle
    if (json.find("\"update\"") == std::string::npos) return false;
    if (json.find("book_ticker") == std::string::npos) return false;

    std::string symbol;
    if (!json_extract_str(json, "s", symbol)) return false;

    Pair p = string_to_pair(symbol);
    if (p == Pair::COUNT) return false;

    double bid_price, bid_qty_raw, ask_price, ask_qty_raw;
    uint64_t server_ts;

    if (!json_extract_double(json, "b", bid_price))   return false;
    if (!json_extract_double(json, "B", bid_qty_raw)) return false;
    if (!json_extract_double(json, "a", ask_price))   return false;
    if (!json_extract_double(json, "A", ask_qty_raw)) return false;
    if (!json_extract_u64(json, "t", server_ts))   return false;

    // Multiplier ile normalize et
    double multiplier = 1.0;
    auto it = multipliers_.find(symbol);
    if (it != multipliers_.end()) {
        multiplier = it->second;
    }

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

void GateIOFeed::on_message(const std::string& msg) {
    Ticker t;
    if (parse_ticker(msg, t)) {
        emit(t);
    }
}

void GateIOFeed::start() {
    running_ = true;

    ws_.setOnMessageCallback([this](const ix::WebSocketMessagePtr& msg) {
        if (!running_) return;

        switch (msg->type) {
            case ix::WebSocketMessageType::Message:
                on_message(msg->str);
                break;
            case ix::WebSocketMessageType::Open:
                std::cout << "[GateIO] Connected\n";
                send_subscribe();
                break;
            case ix::WebSocketMessageType::Close:
                std::cout << "[GateIO] Disconnected\n";
                break;
            case ix::WebSocketMessageType::Error:
                std::cerr << "[GateIO] Error: " << msg->errorInfo.reason << "\n";
                break;
            default:
                break;
        }
    });

    ws_.start();
    std::cout << "[GateIO] Connecting to futures book ticker stream...\n";
}

void GateIOFeed::stop() {
    running_ = false;
    ws_.stop();
    std::cout << "[GateIO] Stopped\n";
}

} // namespace futures_arb
