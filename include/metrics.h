#pragma once

#include "types.h"
#include <vector>
#include <string>
#include <iostream>
#include <algorithm>
#include <numeric>

namespace futures_arb {

// RAII scope timer: olusturulunca baslat, yok edilince kaydet
class ScopeTimer {
public:
    ScopeTimer(std::vector<uint64_t>& storage)
        : storage_(storage), start_(now_ns()) {}

    ~ScopeTimer() {
        storage_.push_back(now_ns() - start_);
    }

    // elapsed so far (for intermediate checks)
    uint64_t elapsed_ns() const { return now_ns() - start_; }

private:
    std::vector<uint64_t>& storage_;
    uint64_t start_;
};

struct LatencyStats {
    std::string label;
    uint64_t count = 0;
    double mean_us = 0;
    double median_us = 0;
    double p90_us = 0;
    double p99_us = 0;
    double min_us = 0;
    double max_us = 0;
};

class LatencyTracker {
public:
    // Her asamanin latency'sini kaydet
    std::vector<uint64_t> json_parse_ns;
    std::vector<uint64_t> arb_check_ns;
    std::vector<uint64_t> end_to_end_ns;  // mesaj gelisi -> trade karari

    LatencyStats compute_stats(const std::string& label,
                                std::vector<uint64_t>& data) const {
        LatencyStats s;
        s.label = label;
        if (data.empty()) return s;

        std::sort(data.begin(), data.end());
        s.count = data.size();

        double sum = 0;
        for (auto v : data) sum += v;
        s.mean_us = (sum / data.size()) / 1000.0;
        s.median_us = data[data.size() / 2] / 1000.0;
        s.p90_us = data[std::min(data.size() - 1, (size_t)(data.size() * 0.9))] / 1000.0;
        s.p99_us = data[std::min(data.size() - 1, (size_t)(data.size() * 0.99))] / 1000.0;
        s.min_us = data.front() / 1000.0;
        s.max_us = data.back() / 1000.0;

        return s;
    }

    void print_report() {
        std::cout << "\n========================================\n";
        std::cout << "       LATENCY REPORT (microseconds)\n";
        std::cout << "========================================\n\n";

        auto print_stats = [](const LatencyStats& s) {
            std::cout << s.label << ":\n";
            std::cout << "  Count:  " << s.count << "\n";
            std::cout << "  Mean:   " << s.mean_us << " us\n";
            std::cout << "  Median: " << s.median_us << " us\n";
            std::cout << "  P90:    " << s.p90_us << " us\n";
            std::cout << "  P99:    " << s.p99_us << " us\n";
            std::cout << "  Min:    " << s.min_us << " us\n";
            std::cout << "  Max:    " << s.max_us << " us\n\n";
        };

        print_stats(compute_stats("JSON Parse", json_parse_ns));
        print_stats(compute_stats("Arbitrage Check", arb_check_ns));
        print_stats(compute_stats("End-to-End", end_to_end_ns));
    }
};

} // namespace futures_arb
