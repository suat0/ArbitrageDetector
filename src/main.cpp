#include "types.h"
#include "json_utils.h"
#include "file_feed.h"
#include "binance_feed.h"
#include "gateio_feed.h"
#include "arbitrage_detector.h"
#include "funding_manager.h"
#include <httplib.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <csignal>
#include <iomanip>

static std::atomic<bool> g_running{true};
void signal_handler(int) { g_running = false; }

futures_arb::MultiplierMap fetch_gateio_multipliers() {
    futures_arb::MultiplierMap m;
    try {
        httplib::SSLClient cli("api.gateio.ws");
        cli.set_connection_timeout(5);
        cli.set_read_timeout(5);

        const char* contracts[] = {"BTC_USDT", "ETH_USDT", "SOL_USDT",
                                   "XRP_USDT", "DOGE_USDT", "XAG_USDT"};

        for (const char* contract : contracts) {
            std::string path = "/api/v4/futures/usdt/contracts/";
            path += contract;

            auto res = cli.Get(path);
            if (!res || res->status != 200) {
                std::cerr << "[REST] Failed to fetch " << contract << " info\n";
                continue;
            }

            double multiplier = 1.0;
            futures_arb::json_extract_double(res->body, "quanto_multiplier", multiplier);
            m[contract] = multiplier;
            std::cout << "[REST] " << contract << " multiplier=" << multiplier << "\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "[REST] Error fetching multipliers: " << e.what() << "\n";
    }
    return m;
}

futures_arb::MultiplierMap get_fallback_multipliers() {
    futures_arb::MultiplierMap m;
    m["XAG_USDT"]  = 0.001;
    m["BTC_USDT"]  = 0.0001;
    m["ETH_USDT"]  = 0.01;
    m["SOL_USDT"]  = 1.0;
    m["XRP_USDT"]  = 10.0;
    m["DOGE_USDT"] = 10.0;
    return m;
}

struct RunResult {
    std::string label;
    uint64_t opportunities = 0;
    uint64_t trades = 0;
    double realized_pnl = 0.0;
    double unrealized_pnl = 0.0;
    double total_pnl = 0.0;
    double volume = 0.0;
    uint64_t skipped_balance = 0;
    uint64_t skipped_score = 0;
    uint64_t funding_closes = 0;
};

RunResult extract_result(const std::string& label, const futures_arb::ArbitrageDetector& det) {
    const auto& s = det.stats();
    RunResult r;
    r.label = label;
    r.opportunities = s.opportunities_found;
    r.trades = s.trades_executed;
    r.realized_pnl = s.total_realized_pnl;
    r.unrealized_pnl = s.total_unrealized_pnl;
    r.total_pnl = s.total_realized_pnl + s.total_unrealized_pnl;
    r.volume = s.total_volume;
    r.skipped_balance = s.skipped_no_balance;
    r.skipped_score = s.skipped_low_score;
    r.funding_closes = s.funding_forced_closes;
    return r;
}

void print_comparison(const std::vector<RunResult>& results) {
    std::cout << "\n\n========================================\n";
    std::cout << "  PART E - COMPARISON\n";
    std::cout << "========================================\n\n";

    std::cout << std::left << std::setw(25) << "Metric";
    for (const auto& r : results)
        std::cout << std::setw(22) << r.label;
    std::cout << "\n" << std::string(25 + 22 * results.size(), '-') << "\n";

    auto row = [&](const char* label, auto getter) {
        std::cout << std::left << std::setw(25) << label;
        for (const auto& r : results)
            std::cout << std::setw(22) << getter(r);
        std::cout << "\n";
    };

    row("Opportunities",    [](const RunResult& r) { return std::to_string(r.opportunities); });
    row("Trades executed",  [](const RunResult& r) { return std::to_string(r.trades); });

    auto fmt_d = [](double v) {
        std::ostringstream os;
        os << std::fixed << std::setprecision(4) << v;
        return os.str();
    };

    auto row_d = [&](const char* label, auto getter) {
        std::cout << std::left << std::setw(25) << label;
        for (const auto& r : results)
            std::cout << std::setw(22) << fmt_d(getter(r));
        std::cout << "\n";
    };

    row_d("Realized PnL (USDT)",   [](const RunResult& r) { return r.realized_pnl; });
    row_d("Unrealized PnL (USDT)", [](const RunResult& r) { return r.unrealized_pnl; });
    row_d("Total PnL (USDT)",      [](const RunResult& r) { return r.total_pnl; });
    row_d("Volume (USDT)",         [](const RunResult& r) { return r.volume; });
    row("Skipped (balance)",    [](const RunResult& r) { return std::to_string(r.skipped_balance); });
    row("Skipped (score)",      [](const RunResult& r) { return std::to_string(r.skipped_score); });
    row("Funding closes",       [](const RunResult& r) { return std::to_string(r.funding_closes); });
}

void run_file_replay(const std::string& filepath, const futures_arb::MultiplierMap& multipliers) {
    std::vector<RunResult> results;

    // Part B
    {
        std::cout << "\n>>> PART B - File Replay (unconstrained, no funding)\n";
        futures_arb::FileFeed feed(filepath, multipliers);
        futures_arb::ArbitrageDetector detector(futures_arb::RunMode::UNCONSTRAINED);
        uint64_t count = 0;
        feed.set_on_ticker([&](const futures_arb::Ticker& t) { detector.on_ticker(t); count++; });
        auto start = futures_arb::now_ns();
        feed.start();
        auto ms = (futures_arb::now_ns() - start) / 1'000'000;
        detector.finalize();
        std::cout << "Processed " << count << " msgs in " << ms << " ms ("
                  << count * 1000 / std::max(ms, (uint64_t)1) << " msg/sec)\n";
        detector.print_report();

        auto& det_lat = detector.latency();
        auto& feed_lat = feed.latency();
        det_lat.json_parse_ns = std::move(feed_lat.json_parse_ns);
        det_lat.print_report();

        results.push_back(extract_result("Part B", detector));
    }

    // Part D (constrained + funding aware)
    {
        std::cout << "\n>>> PART D - File Replay (constrained, 1000 USDT/exchange)\n";
        std::cout << "Note: Funding fees are not applied in file replay (no real-time rates)\n";
        std::cout << "      but the constrained logic includes funding scoring when rates are available.\n";
        futures_arb::FileFeed feed(filepath, multipliers);
        futures_arb::ArbitrageDetector detector(futures_arb::RunMode::CONSTRAINED);
        uint64_t count = 0;
        feed.set_on_ticker([&](const futures_arb::Ticker& t) { detector.on_ticker(t); count++; });
        auto start = futures_arb::now_ns();
        feed.start();
        auto ms = (futures_arb::now_ns() - start) / 1'000'000;
        detector.finalize();
        std::cout << "Processed " << count << " msgs in " << ms << " ms\n";
        detector.print_report();

        results.push_back(extract_result("Part D", detector));
    }

    // Part E comparison
    print_comparison(results);
}

void run_live(const futures_arb::MultiplierMap& multipliers, int duration_seconds) {
    std::vector<RunResult> results;

    auto run_mode = [&](futures_arb::RunMode mode, const char* label, bool with_funding) {
        std::cout << "\n>>> " << label << " - " << duration_seconds << " seconds\n";

        futures_arb::FundingManager funding_mgr;
        futures_arb::ArbitrageDetector detector(mode, with_funding ? &funding_mgr : nullptr);
        std::mutex mtx;
        std::atomic<uint64_t> msg_count{0};

        auto callback = [&](const futures_arb::Ticker& t) {
            std::lock_guard<std::mutex> lock(mtx);
            detector.on_ticker(t);
            uint64_t n = ++msg_count;
            if (n % 5000 == 0) std::cout << "\rLive messages: " << n << std::flush;
        };

        futures_arb::BinanceFeed binance;
        futures_arb::GateIOFeed gateio(multipliers);
        binance.set_on_ticker(callback);
        gateio.set_on_ticker(callback);

        if (with_funding) funding_mgr.start();
        binance.start();
        gateio.start();

        auto start = std::chrono::steady_clock::now();
        while (g_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            auto elapsed = std::chrono::steady_clock::now() - start;
            if (std::chrono::duration_cast<std::chrono::seconds>(elapsed).count() >= duration_seconds)
                break;
        }

        binance.stop();
        gateio.stop();
        if (with_funding) { funding_mgr.print_rates(); funding_mgr.stop(); }

        std::cout << "\n\nLive session ended. Messages: " << msg_count.load() << "\n";
        detector.finalize();
        detector.print_report();
        detector.latency().print_report();

        results.push_back(extract_result(label, detector));
    };

    // Part B: Live unconstrained
    run_mode(futures_arb::RunMode::UNCONSTRAINED, "Part B (live)", false);
    g_running = true;

    // Part C: Live funding aware
    run_mode(futures_arb::RunMode::FUNDING_AWARE, "Part C (live)", true);
    g_running = true;

    // Part D: Live constrained + funding
    run_mode(futures_arb::RunMode::CONSTRAINED, "Part D (live)", true);

    // Part E comparison
    print_comparison(results);
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);
    std::cout << "Futures Arbitrage Detection System\n";
    std::cout << "================================\n";

    // Fetch multipliers from GateIO REST API, fallback to hardcoded
    std::cout << "\nFetching GateIO contract multipliers...\n";
    auto multipliers = fetch_gateio_multipliers();
    if (multipliers.empty()) {
        std::cout << "REST fetch failed, using fallback multipliers\n";
        multipliers = get_fallback_multipliers();
    }

    std::string mode = "file";
    if (argc > 1) mode = argv[1];

    if (mode == "live") {
        int seconds = 60;
        if (argc > 2) seconds = std::atoi(argv[2]);
        run_live(multipliers, seconds);
    } else {
        std::string filepath = "data/tickers.txt";
        if (argc > 2) filepath = argv[2];
        run_file_replay(filepath, multipliers);
    }

    return 0;
}
