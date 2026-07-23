#pragma once

#include "types.h"
#include <array>
#include <cmath>
#include <iostream>

namespace futures_arb {

struct ExchangeAccount {
    double balance = 1000.0;        // baslangic USDT
    double used_margin = 0.0;       // acik pozisyonlarda bagli USDT
    double available() const { return balance - used_margin; }
};

// Pair bazinda acik pozisyon
struct OpenPosition {
    bool active = false;
    Pair pair;
    Exchange exchange;
    Side side;              // BUY = long, SELL = short
    double qty = 0.0;
    double entry_price = 0.0;
    double notional() const { return qty * entry_price; }
};

class PositionManager {
public:
    PositionManager();

    // Trade yapilabilir mi? Balance ve min order kontrolu
    bool can_open(Exchange exch, double qty, double price) const;

    // Pozisyon ac — balance'dan dusur
    void open_position(Pair pair, Exchange exch, Side side,
                       double qty, double price);

    // Pozisyon kapat — balance'a ekle (PnL dahil)
    double close_position(Pair pair, Exchange exch, double exit_price);

    // Mevcut pozisyon bilgisi
    const OpenPosition& get_position(Pair pair, Exchange exch) const;
    bool has_open_position(Pair pair, Exchange exch) const;

    // Hesap durumu
    const ExchangeAccount& account(Exchange exch) const;

    // Max trade qty: balance kisitina gore
    double max_qty(Exchange exch, double price) const;

    // Heuristik skor: bu firsata girmeli miyiz?
    double score_opportunity(double spread, double baseline_spread,
                             double available_qty, double avg_duration_ms) const;

    void print_status() const;

private:
    ExchangeAccount binance_account_;
    ExchangeAccount gateio_account_;

    // pair x exchange pozisyonlari
    // index: pair * 2 + exchange
    static constexpr int MAX_POSITIONS = static_cast<int>(Pair::COUNT) * 2;
    std::array<OpenPosition, MAX_POSITIONS> positions_;

    int pos_index(Pair p, Exchange e) const {
        return static_cast<int>(p) * 2 + static_cast<int>(e);
    }

    ExchangeAccount& account_mut(Exchange exch) {
        return (exch == Exchange::Binance) ? binance_account_ : gateio_account_;
    }

    static constexpr double MIN_NOTIONAL = 5.0; // minimum 5 USDT islem
};

} // namespace futures_arb
