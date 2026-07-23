#pragma once

#include "data_feed.h"
#include <ixwebsocket/IXWebSocket.h>
#include <atomic>
#include <string>

namespace futures_arb {

class BinanceFeed : public DataFeed {
public:
    BinanceFeed();
    void start() override;
    void stop() override;

private:
    void on_message(const std::string& msg);
    bool parse_ticker(const std::string& json, Ticker& out);

    ix::WebSocket ws_;
    std::atomic<bool> running_{false};
};

} // namespace futures_arb
