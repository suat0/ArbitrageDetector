#pragma once

#include <string>
#include <cstdint>
#include <cstdlib>
#include <cctype>

namespace futures_arb {

inline bool json_extract_str(const std::string& json, const char* key, std::string& out) {
    std::string p1 = std::string("\"") + key + "\":\"";
    std::string p2 = std::string("\"") + key + "\": \"";
    auto pos = json.find(p1);
    if (pos == std::string::npos) pos = json.find(p2);
    if (pos != std::string::npos) {
        pos = json.find('"', json.find(':', pos) + 1);
        if (pos == std::string::npos) return false;
        pos++;
        auto end = json.find('"', pos);
        if (end != std::string::npos) {
            out = json.substr(pos, end - pos);
            return true;
        }
    }
    return false;
}

inline bool json_extract_double(const std::string& json, const char* key, double& out) {
    std::string str_val;
    if (json_extract_str(json, key, str_val)) {
        out = std::stod(str_val);
        return true;
    }
    std::string p1 = std::string("\"") + key + "\":";
    std::string p2 = std::string("\"") + key + "\": ";
    auto pos = json.find(p1);
    if (pos == std::string::npos) pos = json.find(p2);
    if (pos != std::string::npos) {
        pos = json.find(':', pos) + 1;
        while (pos < json.size() && json[pos] == ' ') pos++;
        if (pos < json.size() && (json[pos] == '-' || std::isdigit(static_cast<unsigned char>(json[pos])))) {
            auto end = json.find_first_of(",} \n\r", pos);
            if (end != std::string::npos) {
                out = std::stod(json.substr(pos, end - pos));
                return true;
            }
        }
    }
    return false;
}

inline bool json_extract_u64(const std::string& json, const char* key, uint64_t& out) {
    std::string p1 = std::string("\"") + key + "\":";
    std::string p2 = std::string("\"") + key + "\": ";
    auto pos = json.find(p1);
    if (pos == std::string::npos) pos = json.find(p2);
    if (pos != std::string::npos) {
        pos = json.find(':', pos) + 1;
        while (pos < json.size() && json[pos] == ' ') pos++;
        if (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos]))) {
            out = std::strtoull(json.c_str() + pos, nullptr, 10);
            return true;
        }
    }
    return false;
}

} // namespace futures_arb
