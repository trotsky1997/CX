// SPDX-License-Identifier: Apache-2.0
#include "catalog_winget_yaml_document.hpp"

#include <yaml.h>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>

namespace cx::upstream_native {
namespace {

class Parser {
public:
    yaml_parser_t value{};

    explicit Parser(std::string_view bytes) {
        if (!yaml_parser_initialize(&value))
            throw std::invalid_argument("Cannot initialize YAML parser");
        // libyaml requires a non-null input pointer even for an empty input.
        static const unsigned char empty = 0;
        const auto* input = bytes.empty() ? &empty :
            reinterpret_cast<const unsigned char*>(bytes.data());
        yaml_parser_set_input_string(&value, input, bytes.size());
    }
    ~Parser() { yaml_parser_delete(&value); }
    Parser(const Parser&) = delete;
    Parser& operator=(const Parser&) = delete;
};

class Document {
public:
    yaml_document_t value{};

    explicit Document(Parser& parser) {
        if (!yaml_parser_load(&parser.value, &value)) {
            const char* problem = parser.value.problem;
            throw std::invalid_argument(problem ? problem : "Invalid YAML document");
        }
    }
    ~Document() { yaml_document_delete(&value); }
    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;
};

class Decoder {
    yaml_document_t& document_;
    const Bounds& bounds_;
    std::size_t visits_ = 0;
    std::set<const yaml_node_t*> active_;

    class ActiveNode {
        std::set<const yaml_node_t*>& active_;
        const yaml_node_t* node_;
    public:
        ActiveNode(std::set<const yaml_node_t*>& active, const yaml_node_t* node)
            : active_(active), node_(node) {
            if (!active_.insert(node_).second)
                throw std::invalid_argument("Recursive YAML alias");
        }
        ~ActiveNode() { active_.erase(node_); }
        ActiveNode(const ActiveNode&) = delete;
        ActiveNode& operator=(const ActiveNode&) = delete;
    };

    void charge(std::size_t depth) {
        if (depth > bounds_.max_depth)
            throw std::length_error("YAML depth exceeds limit");
        if (visits_ >= bounds_.max_records)
            throw std::length_error("YAML node count exceeds limit");
        ++visits_;
    }

    static std::string scalar(const yaml_node_t& node) {
        return std::string(reinterpret_cast<const char*>(node.data.scalar.value),
                           node.data.scalar.length);
    }

    yaml_node_t* node_at(int index) {
        auto* node = yaml_document_get_node(&document_, index);
        if (!node)
            throw std::invalid_argument("Invalid YAML node reference");
        return node;
    }

public:
    Decoder(yaml_document_t& document, const Bounds& bounds)
        : document_(document), bounds_(bounds) {}

    Json decode(yaml_node_t* node, std::size_t depth = 0) {
        if (!node)
            throw std::invalid_argument("Empty YAML document");
        charge(depth);
        ActiveNode active(active_, node);
        switch (node->type) {
        case YAML_SCALAR_NODE:
            return scalar(*node);
        case YAML_SEQUENCE_NODE: {
            Json result = Json::array();
            for (auto* item = node->data.sequence.items.start;
                 item != node->data.sequence.items.top; ++item) {
                if (depth == std::numeric_limits<std::size_t>::max())
                    throw std::length_error("YAML depth exceeds limit");
                result.push_back(decode(node_at(*item), depth + 1));
            }
            return result;
        }
        case YAML_MAPPING_NODE: {
            Json result = Json::object();
            for (auto* pair = node->data.mapping.pairs.start;
                 pair != node->data.mapping.pairs.top; ++pair) {
                if (depth == std::numeric_limits<std::size_t>::max())
                    throw std::length_error("YAML depth exceeds limit");
                charge(depth + 1);
                auto* key_node = node_at(pair->key);
                if (key_node->type != YAML_SCALAR_NODE)
                    throw std::invalid_argument("Non-scalar YAML mapping key");
                auto key = scalar(*key_node);
                if (result.contains(key))
                    throw std::invalid_argument("Duplicate YAML mapping key");
                result[key] = decode(node_at(pair->value), depth + 1);
            }
            return result;
        }
        default:
            throw std::invalid_argument("Unsupported YAML node");
        }
    }
};

} // namespace

Json parse_winget_manifest_document(std::string_view bytes, const Bounds& bounds) {
    if (bytes.size() > bounds.max_shard_bytes)
        throw std::length_error("Manifest exceeds shard byte limit");
    if (bytes.empty())
        throw std::invalid_argument("Empty manifest");

    Parser parser(bytes);
    Document document(parser);
    auto* root = yaml_document_get_root_node(&document.value);
    if (!root)
        throw std::invalid_argument("Empty manifest");
    Decoder decoder(document.value, bounds);
    Json result = decoder.decode(root);

    // Loading again consumes the stream terminator or detects another document.
    Document trailing(parser);
    if (yaml_document_get_root_node(&trailing.value))
        throw std::invalid_argument("Multiple YAML documents");

    // Validate through YAML first so duplicate JSON keys are rejected too.
    // Plain JSON retains numbers, booleans and null for existing callers.
    Json json = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (!json.is_discarded())
        return json;
    return result;
}

} // namespace cx::upstream_native
