// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../src/checkpoint.hpp"

namespace dapo {
// Read one JSON record per accepted batch. Only paths, checkpoint cadence and
// wall times may differ after a restart. The data and rollout fingerprints
// are diagnostics. The checkpoint comparison still checks every FP32 bit.
class Trace {
    std::istream &input;
    std::int64_t batches, per_batch, groups, size, epochs, mini, limit;
    std::int64_t sampled = 0, actions = 0, scored = 0, kept = 0, non_eos = 0;
    std::int64_t multi = 0, longest = 0, penalized = 0, skipped = 0, initial_clips = 0;
    double max_drift = 0;

  public:
    Trace(std::istream &stream, const Json &metadata)
        : input(stream), batches(metadata.at("batches").integer()) {
        require(batches > 0, "empty trace");
        per_batch = metadata.at("updates").integer() / batches;
        auto cfg = parse(metadata.at("config").string(), "trace settings");
        groups = cfg.at("groups").integer();
        size = cfg.at("size").integer();
        epochs = cfg.at("epochs").integer();
        mini = cfg.at("minibatch").integer();
        limit = cfg.at("maxNew").integer();
        require(limit >= 1 && limit <= 2047, "invalid checkpoint response limit");
    }

    std::string read(std::int64_t batch) {
        std::string line;
        require(bool(std::getline(input, line)), "incomplete batch trace");
        auto row = parse(line, "batch trace");
        auto count = [&](const char *key) {
            auto n = row.at(key).integer();
            require(n >= 0 && n <= 1000000000000LL, "invalid count " + std::string(key));
            return n;
        };
        auto candidates = count("candidateGroups"), dropped = count("skippedGroups");
        auto retained = count("retained"), tokens = count("tokens"), draws = count("sampledTokens");
        auto stops = count("stopped"), content = count("nonEosTokens");
        auto responses = count("multiTokenResponses"), max_len = count("maxNonEosLength");
        auto before = count("preUpdateTokens"), clips = count("preUpdateClipped");
        auto penalties = count("penalizedResponses");
        require(batch <= batches && count("batch") == batch &&
                    count("updates") == batch * per_batch && count("batchUpdates") == per_batch,
                "trace batch schedule mismatch");
        require(candidates == groups + dropped && candidates <= 1000000 &&
                    retained == groups * size && draws >= tokens + dropped * size &&
                    draws <= tokens + dropped * size * limit && tokens >= retained &&
                    tokens <= retained * limit && count("scoredTokens") == tokens * epochs,
                "trace token accounting mismatch");
        require(stops <= retained && content + stops == tokens && responses <= retained &&
                    max_len <= limit && (max_len > 1) == (responses > 0) &&
                    content >= max_len + 2 * std::max<std::int64_t>(0, responses - 1) &&
                    content <= responses * max_len + retained - responses && penalties <= retained,
                "trace response length mismatch");
        auto drift = number(row.at("maxPreUpdateLogpDifference"));
        require(before >= mini && before <= tokens && clips <= before && drift >= 0 &&
                    !row.at("rolloutFingerprint").string().empty(),
                "invalid pre-update trace");
        for (auto key :
             {"accuracy", "meanReward", "policyLoss", "entropy", "minRatio", "maxRatio",
              "clipFraction", "peakGradNorm", "updateNormSum", "approxKl", "learningRate"})
            require(std::isfinite(number(row.at(key))), "non-finite batch metric");
        require(scored <= std::numeric_limits<std::int64_t>::max() - tokens * epochs &&
                    sampled <= std::numeric_limits<std::int64_t>::max() - draws,
                "trace token totals overflow");
        sampled += draws;
        actions += tokens;
        scored += tokens * epochs;
        kept += retained;
        non_eos += content;
        multi += responses;
        longest = std::max(longest, max_len);
        penalized += penalties;
        skipped += dropped;
        initial_clips += clips;
        max_drift = std::max(max_drift, drift);
        for (auto key : {"samplingSeconds", "trainingSeconds", "checkpoint"})
            row.as<Object>().erase(key);
        return encode(row);
    }

    Object finish() {
        std::string extra;
        require(!std::getline(input, extra) && input.eof() && !input.bad(),
                "unexpected trace tail");
        return {{"batches", batches},
                {"sampledTokens", sampled},
                {"tokens", actions},
                {"scoredTokens", scored},
                {"retained", kept},
                {"nonEosTokens", non_eos},
                {"multiTokenResponses", multi},
                {"maxNonEosLength", longest},
                {"penalizedResponses", penalized},
                {"skippedGroups", skipped},
                {"preUpdateClipped", initial_clips},
                {"maxPreUpdateLogpDifference", max_drift}};
    }
};

inline Object compare_traces(std::istream &source, std::istream &other, const Json &config,
                             const Json &info) {
    auto count = config.at("batches").integer();
    require(count > 0 && count == info.at("batches").integer(), "trace batch counts differ");
    Trace a(source, config), b(other, info);
    std::int64_t first = 0;
    for (std::int64_t n = 1; n <= count; ++n)
        if (a.read(n) != b.read(n) && !first)
            first = n;
    return {{"identicalBatches", first == 0},
            {"firstDifferentBatch", first},
            {"checkpoint", a.finish()},
            {"comparison", b.finish()}};
}
} // namespace dapo
