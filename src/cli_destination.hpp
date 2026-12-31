// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>

namespace cx::cli {
// Exact borrowed CLI binding role, not a general value variant. Only these
// live typed lvalues can establish a nonempty binding. The caller owns the
// referent throughout registration/parse; no referent is copied or destroyed.
// The matching private tag is required before the standard object-pointer
// round trip. An unrelated or unknown pointer is not accepted here.
class CliDestination {
public:
    enum class Kind : unsigned char { none, boolean, text, texts, signed_int, unsigned_int, unsigned64, real, path, size };
private:
    void* pointer_=nullptr;
    Kind kind_=Kind::none;
public:
    CliDestination() noexcept=default;
    explicit CliDestination(bool& v) noexcept : pointer_(&v),kind_(Kind::boolean) {}
    explicit CliDestination(std::string& v) noexcept : pointer_(&v),kind_(Kind::text) {}
    explicit CliDestination(std::vector<std::string>& v) noexcept : pointer_(&v),kind_(Kind::texts) {}
    explicit CliDestination(int& v) noexcept : pointer_(&v),kind_(Kind::signed_int) {}
    explicit CliDestination(unsigned int& v) noexcept : pointer_(&v),kind_(Kind::unsigned_int) {}
    explicit CliDestination(std::uint64_t& v) noexcept : pointer_(&v),kind_(Kind::unsigned64) {}
    // On Darwin size_t and uint64_t are distinct unsigned types of the same
    // width. Where size_t aliases an existing role its non-template overload wins.
    template <class T> requires std::is_same<T, std::size_t>::value
    explicit CliDestination(T& v) noexcept : pointer_(&v),kind_(Kind::size) {}
    explicit CliDestination(double& v) noexcept : pointer_(&v),kind_(Kind::real) {}
    explicit CliDestination(std::filesystem::path& v) noexcept : pointer_(&v),kind_(Kind::path) {}
    Kind kind() const noexcept { return kind_; }
    bool* as_bool() const noexcept { return kind_==Kind::boolean?static_cast<bool*>(pointer_):nullptr; }
    std::string* as_text() const noexcept { return kind_==Kind::text?static_cast<std::string*>(pointer_):nullptr; }
    std::vector<std::string>* as_texts() const noexcept { return kind_==Kind::texts?static_cast<std::vector<std::string>*>(pointer_):nullptr; }
    int* as_int() const noexcept { return kind_==Kind::signed_int?static_cast<int*>(pointer_):nullptr; }
    unsigned int* as_uint() const noexcept { return kind_==Kind::unsigned_int?static_cast<unsigned int*>(pointer_):nullptr; }
    std::uint64_t* as_uint64() const noexcept { return kind_==Kind::unsigned64?static_cast<std::uint64_t*>(pointer_):nullptr; }
    std::size_t* as_size() const noexcept { return kind_==Kind::size?static_cast<std::size_t*>(pointer_):nullptr; }
    double* as_real() const noexcept { return kind_==Kind::real?static_cast<double*>(pointer_):nullptr; }
    std::filesystem::path* as_path() const noexcept { return kind_==Kind::path?static_cast<std::filesystem::path*>(pointer_):nullptr; }
};
}
