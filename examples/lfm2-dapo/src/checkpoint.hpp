// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "model.hpp"
#include <random>

namespace dapo {
inline constexpr auto model_id = "LiquidAI/LFM2.5-350M";
inline constexpr auto model_revision = "9921cd4d82c0e3986887aa4b376f9446729ef8a3";
struct TrainingState {
    std::mt19937_64 random;
    int batches = 0;
    std::uint64_t updates = 0;
    std::string config;
    explicit TrainingState(std::uint64_t seed) : random(seed) {}
};

inline Object network_settings(const Setup &setup) {
    return {{"base_model", model_id},
            {"revision", model_revision},
            {"format", "cx.dapo.v1"},
            {"mode", setup.mode == Tune::full   ? "full"
                     : setup.mode == Tune::lora ? "lora"
                                                : "none"},
            {"rank", setup.rank},
            {"alpha", double(setup.alpha)},
            {"fp32", setup.fp32}};
}

inline Json checkpoint_settings(const fs::path &file) {
    std::ifstream input(file, std::ios::binary);
    require(bool(input), "cannot open checkpoint " + file.string());
    std::uint64_t count;
    read_exact(input, &count, sizeof(count));
    require(count > 2 && count <= 16U << 20 && count % 8 == 0, "invalid checkpoint length");
    std::string bytes(count, ' ');
    read_exact(input, bytes.data(), count);
    auto header = parse(bytes, "checkpoint");
    auto config = parse(header.at("__metadata__").at("cx").string(), "checkpoint metadata");
    require(config.at("format").string() == "cx.dapo.v1" &&
                config.at("base_model").string() == model_id &&
                config.at("revision").string() == model_revision,
            "wrong checkpoint format or base revision");
    return config;
}

inline void restore_schedule(const Json &cfg, TrainingState &state) {
    require(cfg.at("config").string() == state.config,
            "training configuration or dataset changed on resume");
    auto config = parse(state.config, "training settings");
    auto groups = config.at("groups").integer(), size = config.at("size").integer();
    auto mini = config.at("minibatch").integer(), epochs = config.at("epochs").integer();
    require(groups >= 1 && groups <= 4096 && size >= 2 && size <= 256 && mini >= 1 &&
                mini <= groups * size && epochs >= 1 && epochs <= 100,
            "invalid checkpoint schedule");
    auto per_batch = (groups * size + mini - 1) / mini * epochs;
    require(state.updates == std::uint64_t(state.batches) * per_batch,
            "optimizer step count disagrees with the batch schedule");
    std::istringstream rng(cfg.at("random").string());
    require(bool(rng >> state.random), "invalid random state");
    rng >> std::ws;
    require(rng.eof(), "unexpected data after random state");
}

inline void restore(const fs::path &file, Network &network, const Setup &setup,
                    TrainingState &state, bool resume) {
    auto cfg = checkpoint_settings(file);
    for (auto &[key, value] : network_settings(setup))
        require(encode(cfg.at(key)) == encode(value), "checkpoint disagrees with " + key);
    bool optimizer = cfg.at("optimizer").as<bool>();
    require(!resume || optimizer, "cannot resume from an export without optimizer state");
    TensorFile f(file, network.fields(optimizer), false);
    require(f.metadata.at("cx").string() == encode(cfg),
            "checkpoint metadata changed during restore");
    auto batches = cfg.at("batches").integer(), updates = cfg.at("updates").integer();
    require(batches >= 0 && batches < 1000000000 && updates >= batches &&
                updates <= 1000000000000LL,
            "invalid counters");
    state.batches = int(batches);
    state.updates = std::uint64_t(updates);
    if (resume)
        restore_schedule(cfg, state);
    network.restore([&](const ParamShape &s) { return f.read<float>(s); }, resume);
}

// Publish only after the entire file is closed. Creating a hard link fails
// atomically if another writer won the same step name. Both paths are siblings.
inline void checkpoint(const fs::path &path, Network &network, const Setup &setup,
                       const TrainingState &state, bool optimizer) {
    require(!path.empty() && path.extension() == ".safetensors",
            "output must end with .safetensors");
    require(!fs::exists(path) && !fs::is_symlink(path), "output already exists " + path.string());
    auto parent = path.has_parent_path() ? path.parent_path() : fs::current_path();
    fs::create_directories(parent);
    auto config = network_settings(setup);
    config["optimizer"] = optimizer;
    config["batches"] = state.batches;
    config["updates"] = state.updates;
    if (optimizer) {
        std::ostringstream rng;
        rng << state.random;
        config["random"] = rng.str();
        config["config"] = state.config;
    }
    Object fields{{"__metadata__", Object{{"cx", encode(config)}}}};
    std::uint64_t cursor = 0;
    auto shapes = network.fields(optimizer);
    require(!shapes.empty(), "no parameters to save");
    for (auto &shape : shapes) {
        auto end = cursor + shape.count() * 4;
        fields[shape.name] = Object{{"dtype", "F32"},
                                    {"shape", numbers(shape.shape)},
                                    {"data_offsets", Array{cursor, end}}};
        cursor = end;
    }
    auto text = encode(fields);
    text.append((8 - text.size() % 8) % 8, ' ');
    std::uint64_t count = text.size();
    require(count <= 16U << 20, "checkpoint metadata too large");
    require(fs::space(parent).available >= cursor + count + 8,
            "insufficient free space for checkpoint");
    auto temp = parent / (".lfm2-" + std::to_string(std::random_device{}()) + ".partial");
    std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
    require(bool(out), "cannot create temporary checkpoint");
    try {
        write_exact(out, &count, 8);
        write_exact(out, text.data(), text.size());
        std::size_t pos = 0;
        network.save(
            [&](const ParamShape &s, std::span<const float> data) {
                require(pos < shapes.size() && shapes[pos].name == s.name &&
                            data.size() == s.count(),
                        "checkpoint field order");
                ++pos;
                write_exact(out, data.data(), data.size_bytes());
            },
            optimizer);
        require(pos == shapes.size(), "incomplete checkpoint");
        out.close();
        require(bool(out) && fs::file_size(temp) == cursor + count + 8, "checkpoint flush failed");
        fs::create_hard_link(temp, path);
    } catch (...) {
        out.close();
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
    fs::remove(temp);
}
} // namespace dapo
