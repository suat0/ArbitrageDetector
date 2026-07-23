#pragma once

#include "types.h"
#include <functional>
#include <unordered_map>
#include <string>

namespace futures_arb {

using TickerCallback = std::function<void(const Ticker&)>;

// GateIO contract multiplier'ları
using MultiplierMap = std::unordered_map<std::string, double>;

class DataFeed {
public:
    virtual ~DataFeed() = default;

    void set_on_ticker(TickerCallback cb) { on_ticker_ = std::move(cb); }

    virtual void start() = 0;
    virtual void stop()  = 0;

protected:
    void emit(const Ticker& t) {
        if (on_ticker_) on_ticker_(t);
    }

    TickerCallback on_ticker_;
};

} // namespace futures_arb
