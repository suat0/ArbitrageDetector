#pragma once

#include "data_feed.h"
#include "metrics.h"
#include <string>

namespace futures_arb {

class FileFeed : public DataFeed {
public:
    FileFeed(const std::string& filepath, const MultiplierMap& gateio_multipliers);

    void start() override;
    void stop() override;

    // Latency tracker — main'den erisilir
    LatencyTracker& latency() { return latency_; }

private:
    bool parse_binance(const std::string& json_line, Ticker& out);
    bool parse_gateio(const std::string& json_line, Ticker& out);

    std::string filepath_;
    MultiplierMap multipliers_;
    bool running_ = false;
    LatencyTracker latency_;
};

} // namespace futures_arb
