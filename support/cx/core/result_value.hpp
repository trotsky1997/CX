#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace cx {

class BadResultAccess final {
  public:
    constexpr const char *what() const noexcept { return "wrong cx::Result alternative"; }
};

template<class E> class Unexpected {
    E error_;
  public:
    using error_type = E;
    template<class G> requires std::is_constructible_v<E,G&&>
    constexpr explicit Unexpected(G&& error) noexcept(std::is_nothrow_constructible_v<E,G&&>)
        : error_(std::forward<G>(error)) {}
    constexpr E& error() & noexcept { return error_; }
    constexpr const E& error() const & noexcept { return error_; }
    constexpr E&& error() && noexcept { return std::move(error_); }
    constexpr const E&& error() const && noexcept { return std::move(error_); }
    constexpr bool operator==(const Unexpected&) const = default;
};
template<class E> Unexpected(E) -> Unexpected<E>;

namespace detail {
struct ResultSuccess {};
struct ResultFailure {};
struct ResultUnit {};

template<class T,class E>
union ResultStorage {
    unsigned char empty;
    T value;
    E error;
    constexpr ResultStorage() noexcept : empty(0) {}
    template<class... A>
    constexpr explicit ResultStorage(ResultSuccess,A&&... args)
        noexcept(std::is_nothrow_constructible_v<T,A&&...>) : value(std::forward<A>(args)...) {}
    template<class... A>
    constexpr explicit ResultStorage(ResultFailure,A&&... args)
        noexcept(std::is_nothrow_constructible_v<E,A&&...>) : error(std::forward<A>(args)...) {}
    constexpr ~ResultStorage() {}
};

template<class T,class E>
inline constexpr bool result_nothrow_transfer =
    std::is_nothrow_move_constructible_v<T> || std::is_nothrow_move_constructible_v<E>;

// Commit a different active alternative only after a potentially throwing
// construction has succeeded or the old alternative has a no-throw restore.
template<class New,class Old,class Arg>
constexpr void result_replace(New* next,Old* old,Arg&& arg) {
    if constexpr(std::is_nothrow_constructible_v<New,Arg&&>) {
        std::destroy_at(old);
        std::construct_at(next,std::forward<Arg>(arg));
    } else if constexpr(std::is_nothrow_move_constructible_v<New>) {
        New prepared(std::forward<Arg>(arg));
        std::destroy_at(old);
        std::construct_at(next,std::move(prepared));
    } else {
        static_assert(std::is_nothrow_move_constructible_v<Old>);
        Old saved(std::move(*old));
        std::destroy_at(old);
        try { std::construct_at(next,std::forward<Arg>(arg)); }
        catch (...) { std::construct_at(old,std::move(saved)); throw; }
    }
}

template<class> struct is_unexpected : std::false_type {};
template<class E> struct is_unexpected<Unexpected<E>> : std::true_type {};
} // namespace detail

// A Result owns exactly one active object, never a value and error together.
// The discriminator changes only after a successful alternative transition.
template<class T,class E>
class Result {
    bool valid_;
    detail::ResultStorage<T,E> slot_;
    constexpr void destroy() noexcept {
        if(valid_) slot_.value.~T();
        else slot_.error.~E();
    }
    template<class U> constexpr void assign_value(U&& value) {
        if(valid_) slot_.value=std::forward<U>(value);
        else {
            detail::result_replace(std::addressof(slot_.value),std::addressof(slot_.error),std::forward<U>(value));
            valid_=true;
        }
    }
    template<class G> constexpr void assign_error(G&& error) {
        if(!valid_) slot_.error=std::forward<G>(error);
        else {
            detail::result_replace(std::addressof(slot_.error),std::addressof(slot_.value),std::forward<G>(error));
            valid_=false;
        }
    }
    constexpr void require_value() const { if(!valid_) throw BadResultAccess{}; }
    constexpr void require_error() const { if(valid_) throw BadResultAccess{}; }
  public:
    using value_type=T;
    using error_type=E;
    constexpr Result() noexcept(std::is_nothrow_default_constructible_v<T>)
        requires std::is_default_constructible_v<T>
        : valid_(true),slot_(detail::ResultSuccess{}) {}
    template<class U> requires (!std::is_same_v<std::remove_cvref_t<U>,Result> &&
                                !detail::is_unexpected<std::remove_cvref_t<U>>::value &&
                                std::is_constructible_v<T,U&&>)
    constexpr Result(U&& value) noexcept(std::is_nothrow_constructible_v<T,U&&>)
        : valid_(true),slot_(detail::ResultSuccess{},std::forward<U>(value)) {}
    template<class G> requires std::is_constructible_v<E,const G&>
    constexpr Result(const Unexpected<G>& error) noexcept(std::is_nothrow_constructible_v<E,const G&>)
        : valid_(false),slot_(detail::ResultFailure{},error.error()) {}
    template<class G> requires std::is_constructible_v<E,G&&>
    constexpr Result(Unexpected<G>&& error) noexcept(std::is_nothrow_constructible_v<E,G&&>)
        : valid_(false),slot_(detail::ResultFailure{},std::move(error).error()) {}
    constexpr Result(const Result& other)
        noexcept(std::is_nothrow_copy_constructible_v<T> && std::is_nothrow_copy_constructible_v<E>)
        requires(std::is_copy_constructible_v<T> && std::is_copy_constructible_v<E>)
        : valid_(other.valid_),slot_() {
        if(valid_) std::construct_at(std::addressof(slot_.value),other.slot_.value);
        else std::construct_at(std::addressof(slot_.error),other.slot_.error);
    }
    constexpr Result(Result&& other)
        noexcept(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_constructible_v<E>)
        requires(std::is_move_constructible_v<T> && std::is_move_constructible_v<E>)
        : valid_(other.valid_),slot_() {
        if(valid_) std::construct_at(std::addressof(slot_.value),std::move(other.slot_.value));
        else std::construct_at(std::addressof(slot_.error),std::move(other.slot_.error));
    }
    constexpr ~Result() { destroy(); }

    constexpr Result& operator=(const Result& other)
        requires(std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T> &&
                 std::is_copy_constructible_v<E> && std::is_copy_assignable_v<E> &&
                 detail::result_nothrow_transfer<T,E>) {
        if(this!=&other) {
            if(other.valid_) assign_value(other.slot_.value);
            else assign_error(other.slot_.error);
        }
        return *this;
    }
    constexpr Result& operator=(Result&& other)
        noexcept(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T> &&
                 std::is_nothrow_move_constructible_v<E> && std::is_nothrow_move_assignable_v<E>)
        requires(std::is_move_constructible_v<T> && std::is_move_assignable_v<T> &&
                 std::is_move_constructible_v<E> && std::is_move_assignable_v<E> &&
                 detail::result_nothrow_transfer<T,E>) {
        if(this!=&other) {
            if(other.valid_) assign_value(std::move(other.slot_.value));
            else assign_error(std::move(other.slot_.error));
        }
        return *this;
    }
    template<class U> requires (!std::is_same_v<std::remove_cvref_t<U>,Result> &&
                                !detail::is_unexpected<std::remove_cvref_t<U>>::value &&
                                std::is_constructible_v<T,U&&> && std::is_assignable_v<T&,U&&> &&
                                detail::result_nothrow_transfer<T,E>)
    constexpr Result& operator=(U&& value) { assign_value(std::forward<U>(value)); return *this; }
    template<class G> requires (std::is_constructible_v<E,const G&> && std::is_assignable_v<E&,const G&> &&
                                detail::result_nothrow_transfer<T,E>)
    constexpr Result& operator=(const Unexpected<G>& error) { assign_error(error.error());return *this; }
    template<class G> requires (std::is_constructible_v<E,G&&> && std::is_assignable_v<E&,G&&> &&
                                detail::result_nothrow_transfer<T,E>)
    constexpr Result& operator=(Unexpected<G>&& error) { assign_error(std::move(error).error());return *this; }

    [[nodiscard]] constexpr bool has_value() const noexcept {return valid_;}
    constexpr explicit operator bool() const noexcept {return valid_;}
    // Explicit checked access throws on wrong alternative. Strict also requires
    // presence before the unchecked operators and error() contract.
    constexpr T& value() & {require_value();return slot_.value;}
    constexpr const T& value() const & {require_value();return slot_.value;}
    constexpr T&& value() && {require_value();return std::move(slot_.value);}
    constexpr const T&& value() const && {require_value();return std::move(slot_.value);}
    constexpr T& operator*() & noexcept {return slot_.value;}
    constexpr const T& operator*() const & noexcept {return slot_.value;}
    constexpr T&& operator*() && noexcept {return std::move(slot_.value);}
    constexpr const T&& operator*() const && noexcept {return std::move(slot_.value);}
    constexpr T* operator->() noexcept {return std::addressof(slot_.value);}
    constexpr const T* operator->() const noexcept {return std::addressof(slot_.value);}
    constexpr E& error() & {require_error();return slot_.error;}
    constexpr const E& error() const & {require_error();return slot_.error;}
    constexpr E&& error() && {require_error();return std::move(slot_.error);}
    constexpr const E&& error() const && {require_error();return std::move(slot_.error);}

    template<class U> constexpr T value_or(U&& fallback) const & {
        return valid_ ? slot_.value : static_cast<T>(std::forward<U>(fallback));
    }
    template<class U> constexpr T value_or(U&& fallback) && {
        return valid_ ? std::move(slot_.value) : static_cast<T>(std::forward<U>(fallback));
    }
    template<class F> constexpr auto transform_error(F&& f) const & {
        using G=std::remove_cvref_t<decltype(std::invoke(std::forward<F>(f),slot_.error))>;
        if(valid_) return Result<T,G>(slot_.value);
        return Result<T,G>(Unexpected(std::invoke(std::forward<F>(f),slot_.error)));
    }
    template<class F> constexpr auto transform_error(F&& f) && {
        using G=std::remove_cvref_t<decltype(std::invoke(std::forward<F>(f),std::move(slot_.error)))>;
        if(valid_) return Result<T,G>(std::move(slot_.value));
        return Result<T,G>(Unexpected(std::invoke(std::forward<F>(f),std::move(slot_.error))));
    }
    constexpr bool operator==(const Result& other) const
        requires requires(const T& t,const E& e) {t==t;e==e;} {
        return valid_==other.valid_ && (valid_ ? slot_.value==other.slot_.value : slot_.error==other.slot_.error);
    }
};

template<class E>
class Result<void,E> {
    Result<detail::ResultUnit,E> storage_;
  public:
    using value_type=void;
    using error_type=E;
    constexpr Result() noexcept = default;
    template<class G> requires std::is_constructible_v<E,const G&>
    constexpr Result(const Unexpected<G>& error) noexcept(std::is_nothrow_constructible_v<E,const G&>)
        : storage_(error) {}
    template<class G> requires std::is_constructible_v<E,G&&>
    constexpr Result(Unexpected<G>&& error) noexcept(std::is_nothrow_constructible_v<E,G&&>)
        : storage_(std::move(error)) {}
    constexpr bool has_value() const noexcept {return storage_.has_value();}
    constexpr explicit operator bool() const noexcept {return has_value();}
    constexpr void value() const {storage_.value();}
    constexpr void operator*() const noexcept {}
    constexpr E& error() & {return storage_.error();}
    constexpr const E& error() const & {return storage_.error();}
    constexpr E&& error() && {return std::move(storage_).error();}
    constexpr const E&& error() const && {return std::move(storage_).error();}
    template<class G> constexpr Result& operator=(Unexpected<G>&& error) {
        storage_=std::move(error); return *this;
    }
    template<class G> constexpr Result& operator=(const Unexpected<G>& error) {
        storage_=error; return *this;
    }
};
} // namespace cx
