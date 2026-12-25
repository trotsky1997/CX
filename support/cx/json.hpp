// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <expected>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::json::impl
{
struct value;
using array = std::vector<value>;
using object = std::map<std::string, value, std::less<>>;

struct value
{
	using storage = std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double,
	                             std::string, array, object>;
	storage data = nullptr;

	value() = default;
	value(std::nullptr_t) {}
	value(bool v) : data(v) {}
	template<std::signed_integral T> requires (sizeof(T) <= 8)
	value(T n) : data(std::int64_t(n)) {}
	template<std::unsigned_integral T> requires (sizeof(T) <= 8)
	value(T n) : data(std::uint64_t(n)) {}
	value(double n) : data(n) {}
	value(const char* s) : data(std::string(s)) {}
	value(std::string s) : data(std::move(s)) {}
	value(std::string_view s) : data(std::string(s)) {}
	value(array a) : data(std::move(a)) {}
	value(object o) : data(std::move(o)) {}

	template<class T> const T& as() const { return std::get<T>(data); }
	template<class T> T& as() { return std::get<T>(data); }
	template<class T> bool is() const noexcept { return std::holds_alternative<T>(data); }
	const value& at(std::string_view key) const
	{
		const auto& fields = as<object>();
		auto it = fields.find(key);
		if (it == fields.end())
			throw std::out_of_range("missing JSON field");
		return it->second;
	}
	const value& at(std::size_t index) const { return as<array>().at(index); }
	const std::string& string() const { return as<std::string>(); }
	std::int64_t integer() const
	{
		if (auto p = std::get_if<std::uint64_t>(&data))
		{
			if (*p > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
				throw std::out_of_range("integer outside signed range");
			return std::int64_t(*p);
		}
		return as<std::int64_t>();
	}
};

enum class parse_error_kind { syntax, depth_limit, item_limit };
struct parse_limits {
    std::size_t max_depth = 128;
    std::size_t max_items = std::numeric_limits<std::size_t>::max();
};
using path_part = std::variant<std::string, std::size_t>;
struct error
{
	std::size_t offset;
	std::string_view message;
    parse_error_kind kind = parse_error_kind::syntax;
    // Filled only while unwinding a budget failure; no paths allocated on successful reads.
    std::vector<path_part> reversed_path{};
};

inline std::size_t utf8(std::string_view s)
{
	const auto c = static_cast<unsigned char>(s[0]);
	if (c <= 0x7f)
		return 1;
	if (c < 0xc2 || c > 0xf4)
		return 0;
	const std::size_t count = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
	if (s.size() < count)
		return 0;
	for (std::size_t i = 1; i < count; ++i)
		if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80)
			return 0;
	auto next = static_cast<unsigned char>(s[1]);
	if ((c == 0xe0 && next < 0xa0) || (c == 0xed && next >= 0xa0) ||
	    (c == 0xf0 && next < 0x90) || (c == 0xf4 && next >= 0x90))
		return 0;
	return count;
}

inline void append_utf8(std::string& out, unsigned n)
{
	if (n < 0x80)
	{
		out += char(n);
		return;
	}
	if (n < 0x800)
		out += char(0xc0 | (n >> 6));
	else
	{
		if (n < 0x10000)
			out += char(0xe0 | (n >> 12));
		else
		{
			out += char(0xf0 | (n >> 18));
			out += char(0x80 | ((n >> 12) & 63));
		}
		out += char(0x80 | ((n >> 6) & 63));
	}
	out += char(0x80 | (n & 63));
}

struct parser
{
	std::string_view text;
	std::size_t pos = 0;
    parse_limits limits{};
	[[noreturn]] void fail(std::string_view reason) const { throw error{pos, reason}; }
	char peek() const { return pos < text.size() ? text[pos] : '\0'; }
	bool take(char c)
	{
		if (peek() != c)
			return false;
		++pos;
		return true;
	}
	void skip()
	{
		while (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n')
			++pos;
	}
	unsigned hex()
	{
		unsigned n = 0;
		for (int i = 0; i < 4; ++i)
		{
			char c = peek();
			n *= 16;
			if (c >= '0' && c <= '9')
				n += unsigned(c - '0');
			else if (c >= 'a' && c <= 'f')
				n += unsigned(c - 'a') + 10;
			else if (c >= 'A' && c <= 'F')
				n += unsigned(c - 'A') + 10;
			else
				fail("invalid Unicode escape");
			++pos;
		}
		return n;
	}
	std::string read_string()
	{
		if (!take('"'))
			fail("expected a quoted string");
		std::string out;
		while (!take('"'))
		{
			if (static_cast<unsigned char>(peek()) < 32)
				fail("unterminated string or unescaped control character");
			if (!take('\\'))
			{
				auto n = utf8(text.substr(pos));
				if (!n)
					fail("invalid UTF-8");
				out.append(text.substr(pos, n));
				pos += n;
				continue;
			}
			char c = peek();
			if (!c)
				fail("incomplete escape");
			++pos;
			switch (c)
			{
			case '"': case '/': case '\\': out += c; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'u':
			{
				unsigned n = hex();
				if (n >= 0xd800 && n <= 0xdbff)
				{
					if (!take('\\') || !take('u'))
						fail("missing low surrogate");
					unsigned low = hex();
					if (low < 0xdc00 || low > 0xdfff)
						fail("invalid low surrogate");
					n = 0x10000 + (n - 0xd800) * 1024 + (low - 0xdc00);
				}
				else if (n >= 0xdc00 && n <= 0xdfff)
					fail("unpaired low surrogate");
				append_utf8(out, n);
				break;
			}
			default: fail("invalid escape");
			}
		}
		return out;
	}
	void digits()
	{
		auto start = pos;
		while (peek() >= '0' && peek() <= '9')
			++pos;
		if (pos == start)
			fail("expected digits");
	}
	template<class T> value number(std::size_t start)
	{
		T n{};
		auto end = text.data() + pos;
		auto r = std::from_chars(text.data() + start, end, n);
		if (r.ec != std::errc{} || r.ptr != end)
			fail("number outside representable range");
		return n;
	}
	value read_number()
	{
		auto start = pos;
		bool negative = take('-');
		if (!take('0'))
			digits();
		bool fp = take('.');
		if (fp)
			digits();
		if (take('e') || take('E'))
		{
			fp = true;
			if (!take('+'))
				take('-');
			digits();
		}
		if (fp)
			return number<double>(start);
		if (negative)
			return number<std::int64_t>(start);
		return number<std::uint64_t>(start);
	}
    template<class Key>
    value child(unsigned depth, const Key& key) {
        try { return read(depth); }
        catch (error& failure) {
            if (failure.kind != parse_error_kind::syntax) failure.reversed_path.emplace_back(key);
            throw;
        }
    }
    void check_next(std::size_t size) const {
        if (size >= limits.max_items)
            throw error{pos, "JSON collection size limit exceeded", parse_error_kind::item_limit};
    }
	value read(unsigned depth)
	{
		skip();
        if (depth > limits.max_depth || depth > 128)
            throw error{pos, "JSON nesting limit exceeded", parse_error_kind::depth_limit};
		if (peek() == '"')
			return read_string();
		if (take('['))
		{
			array out;
			skip();
			if (!take(']'))
				for (;;)
				{
					skip();
                    check_next(out.size());
                    out.push_back(child(depth + 1,out.size()));
					skip();
					if (take(']'))
						break;
					if (!take(','))
						fail("expected ',' or ']'");
				}
			return out;
		}
		if (take('{'))
		{
			object out;
			skip();
			if (!take('}'))
				for (;;)
				{
					skip();
					check_next(out.size());
                    auto name = read_string();
					skip();
					if (!take(':'))
						fail("expected ':'");
					auto decoded=child(depth + 1, name);
                    if (!out.emplace(std::move(name), std::move(decoded)).second)
						fail("duplicate JSON key");
					skip();
					if (take('}'))
						break;
					if (!take(','))
						fail("expected ',' or '}'");
				}
			return out;
		}
		auto rest = text.substr(pos);
		if (rest.starts_with("null")) { pos += 4; return nullptr; }
		if (rest.starts_with("true")) { pos += 4; return true; }
		if (rest.starts_with("false")) { pos += 5; return false; }
		if (peek() == '-' || (peek() >= '0' && peek() <= '9'))
			return read_number();
		fail("expected a JSON value");
	}
};

inline std::expected<value, error> parse(std::string_view text, parse_limits limits = {})
{
	try
	{
		parser p{text, 0, limits};
		auto item = p.read(0);
		p.skip();
		if (p.pos != text.size())
			p.fail("trailing data");
		return item;
	}
	catch (error& e)
	{
		return std::unexpected(std::move(e));
	}
}

inline void quoted(std::string& out, std::string_view s)
{
	static constexpr char hex[] = "0123456789abcdef";
	out += '"';
	while (!s.empty())
	{
		auto len = utf8(s);
		if (!len)
			throw std::invalid_argument("invalid UTF-8 in JSON string");
		unsigned c = static_cast<unsigned char>(s.front());
		if (c < 32)
		{
			out += "\\u00";
			out += hex[c >> 4];
			out += hex[c & 15];
		}
		else
		{
			if (c == '"' || c == '\\')
				out += '\\';
			out.append(s.substr(0, len));
		}
		s.remove_prefix(len);
	}
	out += '"';
}

inline void encode(std::string& out, const value& item, unsigned depth)
{
	if (depth > 128)
		throw std::length_error("JSON nesting limit exceeded");
	std::visit([&](const auto& x)
	{
		using T = std::remove_cvref_t<decltype(x)>;
		if constexpr (std::is_same_v<T, std::nullptr_t>)
			out += "null";
		else if constexpr (std::is_same_v<T, bool>)
			out += x ? "true" : "false";
		else if constexpr (std::is_same_v<T, std::string>)
			quoted(out, x);
		else if constexpr (std::is_same_v<T, array> || std::is_same_v<T, object>)
		{
			constexpr bool map = std::is_same_v<T, object>;
			out += map ? '{' : '[';
			bool first = true;
			for (auto& v : x)
			{
				if (!first)
					out += ',';
				first = false;
				if constexpr (map)
				{
					quoted(out, v.first);
					out += ':';
					encode(out, v.second, depth + 1);
				}
				else
					encode(out, v, depth + 1);
			}
			out += map ? '}' : ']';
		}
		else
		{
			if constexpr (std::is_same_v<T, double>)
				if (!std::isfinite(x))
					throw std::invalid_argument("non-finite JSON number");
			char temp[64];
			auto r = std::to_chars(temp, temp + sizeof(temp), x);
			if (r.ec != std::errc{})
				throw std::out_of_range("cannot encode number");
			std::string_view token(temp, std::size_t(r.ptr - temp));
			out += token;
			if constexpr (std::is_same_v<T, double>)
				if (token.find_first_of(".eE") == std::string_view::npos)
					out += ".0";
		}
	}, item.data);
}

inline std::string stringify(const value& item)
{
	std::string out;
	encode(out, item, 0);
	return out;
}
}

#ifndef CX_DETAIL_BUILD_MODULE
namespace cx::json
{
	using impl::value;
	using impl::array;
	using impl::object;
	using impl::error;
    using impl::parse_error_kind;
    using impl::parse_limits;
	using impl::parse;
	using impl::stringify;
}
#endif
