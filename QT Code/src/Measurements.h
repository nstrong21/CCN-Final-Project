#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>

// Counters only. Drawing is never repaired, reordered, or filtered here.
struct Measurements {
    using Number = unsigned long long;
    struct Sender {
        Number expected = 0;
        Number highest = 0;
        std::set<Number> seen;
    };
    std::map<Number, Sender> senders;
    std::map<Number, double> sentAt;
    Number sent = 0, received = 0, unique = 0, duplicates = 0, outOfOrder = 0;
    Number sentBytes = 0, receivedBytes = 0, sendErrors = 0, rttSamples = 0;
    double rttSum = 0, rttMin = 0, rttMax = 0;

    void recordSend(Number sequence, Number bytes, double now) {
        ++sent; sentBytes += bytes; sentAt[sequence] = now;
    }
    void watermark(Number sender, Number total) {
        senders[sender].expected = std::max(senders[sender].expected, total);
    }
    void recordReceive(Number sender, Number sequence, Number me, Number bytes, double now) {
        ++received; receivedBytes += bytes;
        auto& source = senders[sender];
        source.expected = std::max(source.expected, sequence);
        if (!source.seen.insert(sequence).second) { ++duplicates; return; }
        ++unique;
        if (sequence < source.highest) ++outOfOrder;
        source.highest = std::max(source.highest, sequence);
        if (sender != me) return;
        auto found = sentAt.find(sequence);
        if (found == sentAt.end()) return;
        const double rtt = now - found->second;
        if (rttSamples == 0) rttMin = rttMax = rtt;
        rttMin = std::min(rttMin, rtt); rttMax = std::max(rttMax, rtt);
        rttSum += rtt; ++rttSamples;
        sentAt.erase(found);
    }
    Number expected() const {
        Number total = 0;
        for (const auto& item : senders) total += item.second.expected;
        return total;
    }
    Number missing() const { return expected() - unique; }
};
