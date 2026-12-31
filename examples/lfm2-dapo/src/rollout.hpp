// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "checkpoint.hpp"
#include "options.hpp"
#include "tokenizer.hpp"
#include "rollout_types.hpp"
#include <iostream>
#include <numeric>
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "tensor_training.hpp"
#endif

namespace dapo {
inline std::vector<Problem> read_data(const Tokenizer &tok, const Options &opts) {
    std::ifstream in(opts.data);
    require(in.good(), "cannot open dataset " + opts.data.string());
    std::vector<Problem> problems;
    int index = 0;
    for (std::string line; std::getline(in, line);) {
        ++index;
        if (trim(line).empty())
            continue;
        auto where = "dataset line " + std::to_string(index);
        require(line.size() <= (2U << 20), where + " exceeds 2 MiB");
        auto d = parse(line, where);
        auto &prompt = d.at("prompt").string();
        require(!prompt.empty(), where + " empty prompt");
        auto ids = tok.prompt(prompt, opts.system, opts.plain);
        require(int(ids.size()) + opts.max_new <= opts.setup.max_context,
                where + " exceeds the requested context, adjust --context or --max-new-tokens");
        auto &answer = d.at("answer");
        auto gold =
            answer.is<std::string>() ? trim(answer.string()) : std::to_string(answer.integer());
        require(!gold.empty() && (opts.exact || integer(gold).has_value()),
                where + " invalid reference answer");
        problems.push_back({std::move(ids), std::move(gold)});
    }
    require(!in.bad() && !problems.empty(), "dataset missing or empty");
    return problems;
}

// FNV-1a detects accidental changes when comparing data and rollout traces.
// Integrity of the downloaded model is checked separately at distribution time.
struct Fingerprint {
    std::uint64_t id = 14695981039346656037ULL;
    void operator()(std::uint64_t x) {
        for (int n = 0; n < 8; n++) {
            id ^= x & 0xff;
            id *= 1099511628211ULL;
            x >>= 8;
        }
    }
};

inline std::string settings(const std::vector<Problem> &dataset, const Options &opt) {
    Fingerprint mix;
    for (auto &row : dataset) {
        mix(row.ids.size());
        for (int n : row.ids)
            mix(n);
        mix(row.answer.size());
        for (unsigned char c : row.answer)
            mix(c);
    }
    Object config{{"dataset", std::to_string(mix.id)},
                  {"examples", dataset.size()},
                  {"maxNew", opt.max_new},
                  {"groups", opt.groups},
                  {"size", opt.group_size},
                  {"tokenTemperature", double(opt.temperature)},
                  {"epochs", opt.epochs},
                  {"minibatch", opt.minibatch},
                  {"low", opt.low},
                  {"high", opt.high},
                  {"lengthBuffer", opt.buffer},
                  {"exact", opt.exact},
                  {"lr", double(opt.lr)},
                  {"warmup", opt.warmup},
                  {"clip", double(opt.max_norm)},
                  {"decay", double(opt.decay)}};
    if (!opt.exact && opt.integer_reward == IntegerReward::v2)
        config["integerReward"] = 2;
    if (opt.tensor_training) config["objectiveBackend"] = "cx.tensor/1";
    return encode(config);
}

inline int choose(std::span<const float> logp, std::mt19937_64 &rng, bool sample, double &entropy) {
    double mass = 0;
    int top = 0;
    for (int i = 0; i < int(logp.size()); ++i) {
        auto p = std::exp(double(logp[i]));
        mass += p;
        entropy -= p * logp[i];
        if (logp[i] > logp[top])
            top = i;
    }
    require(std::isfinite(mass) && std::abs(mass - 1.) < .001, "invalid softmax result");
    if (!sample)
        return top;
    // Use the entire valid vocabulary. The policy used for scoring is the same
    // categorical policy that generates tokens, including its temperature.
    double left = std::generate_canonical<double, 53>(rng) * mass;
    for (int i = 0; i < int(logp.size()); ++i) {
        left -= std::exp(double(logp[i]));
        if (left < 0)
            return i;
    }
    return top;
}

inline Rollout generate(Network &net, const Tokenizer &tok, const Problem &problem,
                        const Options &opts, std::mt19937_64 &rng, bool sample,
                        std::span<const float> first = {}) {
    Rollout r;
    r.ids = problem.ids;
    require(int(r.ids.size()) + opts.max_new <= opts.setup.max_context,
            "response exceeds context budget");
    std::vector<float> current;
    if (first.empty())
        current = net.begin(r.ids, opts.temperature);
    else
        net.rewind();
    for (int j = 0; j < opts.max_new; ++j) {
        if (j)
            current = net.append(r.ids.back(), opts.temperature);
        std::span<const float> lp =
            (!j && !first.empty()) ? first : std::span<const float>(current);
        int id = choose(lp, rng, sample, r.entropy);
        r.old.push_back(lp[id]);
        r.ids.push_back(id);
        if (id == Tokenizer::eos) {
            r.stopped = true;
            break;
        }
    }
    if (first.empty())
        net.finish();
    if (!problem.answer.empty()) {
        r.outcome.success =
            correct(tok.decode(r.response()), problem.answer, opts.exact, opts.integer_reward);
        r.outcome.reward = (r.outcome.success ? 1. : -1.) +
                           length_reward(int(r.old.size()), opts.max_new, opts.buffer);
    }
    return r;
}

struct Batch {
    std::vector<Rollout> items;
    // Retained group provenance is explicit; native Tensor batching does not
    // recover prompt boundaries by searching response token contents.
    std::vector<Problem> retained_problems;
    std::vector<std::size_t> retained_group_sizes;
    std::size_t vocabulary_size = 0;
    int candidates = 0, skipped = 0, wins = 0, stopped = 0;
    std::uint64_t tokens = 0, sampled_tokens = 0;
    double reward = 0, entropy = 0;
    Fingerprint trace;
    std::size_t multi = 0, max_non_eos = 0, penalized = 0;

    void observe(std::size_t row, const Rollout &r) {
        sampled_tokens += r.old.size();
        trace(row);
        trace(r.old.size());
        auto actions = r.response();
        for (std::size_t i = 0; i < actions.size(); ++i) {
            trace(actions[i]);
            trace(std::bit_cast<std::uint32_t>(r.old[i]));
        }
        trace(std::bit_cast<std::uint64_t>(r.outcome.reward));
    }

    void retain(Rollout r) {
        entropy += r.entropy;
        wins += r.outcome.success;
        reward += r.outcome.reward;
        tokens += r.old.size();
        stopped += r.stopped;
        auto length = r.old.size() - r.stopped;
        multi += length > 1;
        max_non_eos = std::max(max_non_eos, length);
        penalized += r.outcome.reward < (r.outcome.success ? 1. : -1.);
        items.push_back(std::move(r));
    }
};
inline Batch collect(Network &net, const Tokenizer &tok, const std::vector<Problem> &dataset,
                     const Options &opt, std::mt19937_64 &rng) {
    std::vector<std::size_t> order(dataset.size());
    std::iota(order.begin(), order.end(), 0);
    Batch batch;
    batch.vocabulary_size = std::size_t(tok.vocabulary());
    while (batch.candidates - batch.skipped < opt.groups) {
        require(
            batch.candidates < opt.attempts,
            "dynamic sampling exhausted " + std::to_string(opt.attempts) +
                " candidate groups, kept " + std::to_string(batch.candidates - batch.skipped) +
                ". No optimizer step for this batch. Check the dataset, reward and temperature.");
        std::size_t pos = batch.candidates % order.size();
        if (!pos)
            std::shuffle(order.begin(), order.end(), rng);
        auto &q = dataset[order[pos]];
        ++batch.candidates;
        std::vector<Rollout> sample;
        std::vector<Outcome> results;
        auto first = net.begin(q.ids, opt.temperature);
        for (int i = 0; i < opt.group_size; ++i) {
            sample.push_back(generate(net, tok, q, opt, rng, true, first));
            results.push_back(sample.back().outcome);
            batch.observe(order[pos], sample.back());
        }
        net.finish();
        if (!normalize(results)) {
            ++batch.skipped;
            continue;
        }
        if (opt.tensor_training) {
            batch.retained_problems.push_back(q);
            batch.retained_group_sizes.push_back(sample.size());
        }
        for (int j = 0; j < opt.group_size; ++j) {
            auto &r = sample.at(j);
            r.outcome = results[j];
            batch.retain(std::move(r));
        }
    }
    return batch;
}

inline Object optimize(Network &net, const Batch &batch, const Options &opt, TrainingState &state) {
#if defined(CX_LFM2_NATIVE_TENSOR)
    std::unique_ptr<TensorRolloutBatch> tensor_batch;
    if (opt.tensor_training) tensor_batch = std::make_unique<TensorRolloutBatch>(
        batch.retained_problems, batch.items, batch.retained_group_sizes, batch.vocabulary_size, opt.tensor_bytes);
#endif
    std::vector<std::size_t> order(batch.items.size());
    std::iota(order.begin(), order.end(), 0);
    std::size_t clipped = 0, seen = 0, initial_scored = 0, initial_clipped = 0;
    double initial_drift = 0.;
    double loss = 0., kl = 0., largest = 0., delta = 0., highest_ratio = 0.,
           lowest_ratio = std::numeric_limits<double>::infinity();
    float lr = 0;
    auto initial = state.updates;
    for (int epoch = 0; epoch < opt.epochs; ++epoch) {
        std::shuffle(order.begin(), order.end(), state.random);
        for (std::size_t i = 0; i < order.size(); i += opt.minibatch) {
            const auto end = std::min(order.size(), i + opt.minibatch);
            std::size_t tokens = 0;
            for (auto j = i; j < end; ++j)
                tokens += batch.items[order[j]].old.size();
            net.zero_grad();
            for (auto j = i; j < end; ++j) {
                const auto &r = batch.items[order[j]];
                auto current = net.score(r.ids, r.prefix(), opt.temperature, true);
                require(current.size() == r.old.size(), "token score alignment");
                std::vector<float> gradient(current.size());
#if defined(CX_LFM2_NATIVE_TENSOR)
                if (tensor_batch) {
                    auto native = tensor_batch->objective(order[j], current, opt.low, opt.high, tokens);
                    if (state.updates == initial) {
                        initial_scored += native.active_tokens;
                        initial_clipped += native.clipped_tokens;
                        for (std::size_t u = 0; u < current.size(); ++u)
                            initial_drift = std::max(initial_drift, std::abs(double(current[u]) - r.old[u]));
                    }
                    gradient = std::move(native.gradient);
                    loss += native.loss * tokens;
                    clipped += native.clipped_tokens;
                    kl += native.kl_sum;
                    if (native.active_tokens) {
                        highest_ratio = std::max(highest_ratio, native.max_ratio);
                        lowest_ratio = std::min(lowest_ratio, native.min_ratio);
                    }
                    seen += native.active_tokens;
                } else
#endif
                {
                for (std::size_t u = 0; u < current.size(); ++u) {
                    auto v = objective(current[u], r.old[u], r.outcome.advantage, opt.low, opt.high,
                                       tokens);
                    // Compare cached decoding to teacher forcing only while the policy
                    // still has exactly the weights used during collection.
                    if (state.updates == initial) {
                        ++initial_scored;
                        initial_clipped += v.clipped;
                        initial_drift =
                            std::max(initial_drift, std::abs(double(current[u]) - r.old[u]));
                    }
                    gradient[u] = float(v.dlogp);
                    loss += v.loss * tokens;
                    clipped += v.clipped;
                    kl += v.ratio - 1. - (double(current[u]) - r.old[u]);
                    highest_ratio = std::max(highest_ratio, v.ratio);
                    lowest_ratio = std::min(lowest_ratio, v.ratio);
                    ++seen;
                }
                }
                net.backward(gradient);
            }
            lr = opt.lr;
            if (state.updates < std::uint64_t(opt.warmup))
                lr *= float(state.updates + 1) / float(opt.warmup);
            auto metrics = net.step(lr, opt.max_norm, opt.decay, ++state.updates);
            largest = std::max(largest, metrics.grad_norm);
            delta += metrics.delta_norm;
        }
    }
    require(seen == batch.tokens * opt.epochs, "lost response token");
    ++state.batches;
    return {{"batch", state.batches},
            {"objectiveBackend", opt.tensor_training ? "cx.tensor.cpu" : "cuda-host-scalar"},
            {"updates", state.updates},
            {"batchUpdates", state.updates - initial},
            {"learningRate", double(lr)},
            {"candidateGroups", batch.candidates},
            {"skippedGroups", batch.skipped},
            {"retained", batch.items.size()},
            {"sampledTokens", batch.sampled_tokens},
            {"tokens", batch.tokens},
            {"stopped", batch.stopped},
            {"nonEosTokens", batch.tokens - batch.stopped},
            {"multiTokenResponses", batch.multi},
            {"maxNonEosLength", batch.max_non_eos},
            {"penalizedResponses", batch.penalized},
            {"rolloutFingerprint", std::to_string(batch.trace.id)},
            {"scoredTokens", seen},
            {"preUpdateTokens", initial_scored},
            {"preUpdateClipped", initial_clipped},
            {"maxPreUpdateLogpDifference", initial_drift},
            {"accuracy", double(batch.wins) / batch.items.size()},
            {"meanReward", batch.reward / batch.items.size()},
            {"entropy", batch.entropy / batch.tokens},
            {"policyLoss", loss / seen},
            {"approxKl", kl / seen},
            {"clipFraction", double(clipped) / seen},
            {"minRatio", lowest_ratio},
            {"maxRatio", highest_ratio},
            {"peakGradNorm", largest},
            {"updateNormSum", delta}};
}

inline Object evaluate(Network &net, const Tokenizer &tok, const std::vector<Problem> &dataset,
                       const Options &opts, TrainingState &state) {
    std::size_t correct = 0, tokens = 0, stopped = 0;
    for (auto &q : dataset) {
        auto r = generate(net, tok, q, opts, state.random, false);
        correct += r.outcome.success;
        tokens += r.old.size();
        stopped += r.stopped;
    }
    return {{"accuracy", double(correct) / dataset.size()},
            {"correct", correct},
            {"examples", dataset.size()},
            {"tokens", tokens},
            {"stopped", stopped}};
}
} // namespace dapo
