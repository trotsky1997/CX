// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/core/result.hpp>
#include <cx/http/exchange.hpp>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::api {

enum class DependencyErrorCode {
    missing, duplicate, cycle, depth_exceeded, invalid_registration, factory_failed
};

struct DependencyKey {
    std::type_index type{typeid(void)};
    std::string name;

    bool operator==(const DependencyKey&) const = default;
    bool operator<(const DependencyKey& other) const {
        if (type != other.type) return type < other.type;
        return name < other.name;
    }
};

struct DependencyError {
    DependencyErrorCode code;
    DependencyKey key;
    std::size_t depth = 0;
};

class DependencyScope;

namespace dependency_detail {
template<class T>
DependencyKey key(std::string name) {
    static_assert(std::is_object_v<T> && !std::is_array_v<T> &&
                  std::is_same_v<T, std::remove_cv_t<T>>);
    return {typeid(T), std::move(name)};
}

using Erased = std::shared_ptr<void>;
using Factory = std::function<Result<Erased, DependencyError>(DependencyScope&)>;
using Entry = std::variant<Erased, Factory>;
using Registry = std::map<DependencyKey, Entry>;
} // namespace dependency_detail

// Configure explicitly before serving requests. Registration must not overlap
// scope use. Factories used by concurrent scopes must be thread-safe.
class DependencyRegistry {
public:
    DependencyRegistry() = default;
    DependencyRegistry(const DependencyRegistry&) = delete;
    DependencyRegistry& operator=(const DependencyRegistry&) = delete;

    template<class T>
    [[nodiscard]] Result<void, DependencyError> singleton(
        std::shared_ptr<T> value, std::string name = {}) {
        auto key = dependency_detail::key<T>(std::move(name));
        if (!value) return std::unexpected(DependencyError{
            DependencyErrorCode::invalid_registration, key});
        if (entries_->contains(key)) return std::unexpected(DependencyError{
            DependencyErrorCode::duplicate, key});
        entries_->emplace(std::move(key), dependency_detail::Erased{std::move(value)});
        return {};
    }

    // Factory signature: Result<std::shared_ptr<T>, DependencyError>(DependencyScope&).
    template<class T, class F>
    [[nodiscard]] Result<void, DependencyError> scoped(F factory, std::string name = {}) {
        auto key = dependency_detail::key<T>(std::move(name));
        if (entries_->contains(key)) return std::unexpected(DependencyError{
            DependencyErrorCode::duplicate, key});
        std::function<Result<std::shared_ptr<T>, DependencyError>(DependencyScope&)> typed =
            std::move(factory);
        if (!typed) return std::unexpected(DependencyError{
            DependencyErrorCode::invalid_registration, key});
        dependency_detail::Factory erased = [typed = std::move(typed), key](DependencyScope& scope)
            -> Result<dependency_detail::Erased, DependencyError> {
            auto result = typed(scope);
            if (!result) return std::unexpected(std::move(result.error()));
            if (!*result) return std::unexpected(DependencyError{
                DependencyErrorCode::factory_failed, key});
            return dependency_detail::Erased{std::move(*result)};
        };
        entries_->emplace(std::move(key), std::move(erased));
        return {};
    }

    [[nodiscard]] DependencyScope scope(const http::Request& request) const;
    DependencyScope scope(http::Request&&) const = delete;
    DependencyScope scope(const http::Request&&) const = delete;

private:
    std::shared_ptr<dependency_detail::Registry> entries_ =
        std::make_shared<dependency_detail::Registry>();
};

// Synchronous, request-local resolver. The request is borrowed and must outlive
// the scope. A scope must not be used concurrently. Resolved shared pointers
// may extend resource lifetime beyond the scope.
class DependencyScope {
public:
    DependencyScope(const DependencyScope&) = delete;
    DependencyScope& operator=(const DependencyScope&) = delete;

    [[nodiscard]] const http::Request& request() const noexcept { return request_; }

    template<class T>
    [[nodiscard]] Result<std::shared_ptr<T>, DependencyError> resolve(std::string name = {}) {
        auto key = dependency_detail::key<T>(std::move(name));
        auto result = resolve_erased(key);
        if (!result) return std::unexpected(std::move(result.error()));
        return std::static_pointer_cast<T>(std::move(*result));
    }

    static constexpr std::size_t max_depth = 64;

private:
    friend class DependencyRegistry;
    DependencyScope(std::shared_ptr<const dependency_detail::Registry> entries,
                    const http::Request& request)
        : entries_(std::move(entries)), request_(request) {}

    Result<dependency_detail::Erased, DependencyError> resolve_erased(const DependencyKey& key) {
        using Code = DependencyErrorCode;
        const auto entry = entries_->find(key);
        if (entry == entries_->end()) return std::unexpected(DependencyError{
            Code::missing, key, active_.size()});
        if (auto value = std::get_if<dependency_detail::Erased>(&entry->second)) return *value;
        if (auto it = cache_.find(key); it != cache_.end()) return it->second;
        if (std::find(active_.begin(), active_.end(), key) != active_.end())
            return std::unexpected(DependencyError{Code::cycle, key, active_.size()});
        if (active_.size() >= max_depth)
            return std::unexpected(DependencyError{Code::depth_exceeded, key, active_.size()});

        const auto checkpoint = created_.size();
        active_.push_back(key);
        struct Pop {
            std::vector<DependencyKey>& stack;
            ~Pop() { stack.pop_back(); }
        } pop{active_};

        auto invoke = [&]() -> Result<dependency_detail::Erased, DependencyError> {
            try {
                return std::get<dependency_detail::Factory>(entry->second)(*this);
            } catch (...) {
                return std::unexpected(DependencyError{Code::factory_failed, key, active_.size()});
            }
        };
        auto result = invoke();
        if (!result) {
            // Discard dependencies constructed solely during this failed resolution.
            while (created_.size() > checkpoint) {
                cache_.erase(created_.back());
                created_.pop_back();
            }
            return result;
        }
        created_.push_back(key);
        try {
            cache_.emplace(key, *result);
        } catch (...) {
            created_.pop_back();
            throw;
        }
        return result;
    }

    std::shared_ptr<const dependency_detail::Registry> entries_;
    const http::Request& request_;
    std::map<DependencyKey, dependency_detail::Erased> cache_;
    std::vector<DependencyKey> active_;
    std::vector<DependencyKey> created_;
};

inline DependencyScope DependencyRegistry::scope(const http::Request& request) const {
    return DependencyScope(entries_, request);
}

} // namespace cx::api
