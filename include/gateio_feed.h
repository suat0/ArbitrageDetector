#pragma once

#include "data_feed.h"
#include <ixwebsocket/IXWebSocket.h>
#include <atomic>
#include <string>

namespace futures_arb {

class GateIOFeed : public DataFeed {
public:
    GateIOFeed(const MultiplierMap& multipliers);
    void start() override;
    void stop() override;

private:
    void on_message(const std::string& msg);
    bool parse_ticker(const std::string& json, Ticker& out);
    void send_subscribe();

    ix::WebSocket ws_;
    MultiplierMap multipliers_;
    std::atomic<bool> running_{false};
};

} // namespace futures_arb
