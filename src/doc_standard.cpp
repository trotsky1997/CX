// SPDX-License-Identifier: Apache-2.0
#include "doc_reference.hpp"
#include "doc_citation.hpp"
#include <string_view>
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <sstream>

namespace cx::reference {
// CX's own compact links. Each entry describes a set of related standard names,
// where to include it and how to form the corresponding cppreference page.
struct Group {
    std::string_view scope, folder, header, names;
};
inline constexpr Group standard_groups[] = {
    {"std", "container", "*",
     "vector array deque forward_list list set map unordered_set unordered_map stack queue span "
     "mdspan flat_map flat_set"},
    {"std", "container", "map", "multimap"},
    {"std", "container", "set", "multiset"},
    {"std", "container", "unordered_map", "unordered_multimap"},
    {"std", "container", "unordered_set", "unordered_multiset"},
    {"std", "container", "queue", "priority_queue"},
    {"std", "string", "string",
     "basic_string string=basic_string wstring=basic_string u8string=basic_string "
     "u16string=basic_string u32string=basic_string"},
    {"std", "string", "string_view",
     "basic_string_view string_view=basic_string_view wstring_view=basic_string_view "
     "u8string_view=basic_string_view"},
    {"std", "string/basic_string", "string",
     "to_string to_wstring getline stoi=stol stol stoll=stol stoul stoull=stoul stof stod=stof "
     "stold=stof"},
    {"std", "string/byte", "cstring",
     "strlen strcpy strncpy memcpy memmove memset memcmp strcmp strncmp strchr strstr"},
    {"std", "utility", "charconv",
     "to_chars from_chars chars_format to_chars_result from_chars_result"},
    {"std", "memory", "memory",
     "unique_ptr shared_ptr weak_ptr allocator allocator_traits enable_shared_from_this addressof "
     "construct_at destroy_at to_address pointer_traits default_delete"},
    {"std", "memory/shared_ptr", "memory",
     "make_shared allocate_shared static_pointer_cast=pointer_cast "
     "dynamic_pointer_cast=pointer_cast const_pointer_cast=pointer_cast"},
    {"std", "memory/unique_ptr", "memory", "make_unique"},
    {"std", "utility", "*", "optional expected variant any tuple initializer_list source_location"},
    {"std", "utility", "utility",
     "pair move forward forward_like swap exchange declval in_place piecewise_construct "
     "integer_sequence index_sequence=integer_sequence make_index_sequence=integer_sequence "
     "as_const to_underlying unreachable"},
    {"std", "utility/optional", "optional", "make_optional nullopt nullopt_t bad_optional_access"},
    {"std", "utility/expected", "expected", "unexpected unexpect_t bad_expected_access"},
    {"std", "utility/variant", "variant",
     "visit get get_if holds_alternative monostate bad_variant_access variant_size "
     "variant_alternative"},
    {"std", "utility/any", "any", "any_cast make_any bad_any_cast"},
    {"std", "utility/tuple", "tuple",
     "make_tuple tie tuple_cat forward_as_tuple tuple_size tuple_element get"},
    {"std", "utility", "tuple", "apply make_from_tuple"},
    {"std", "utility/pair", "utility", "get make_pair"},
    {"std", "utility", "functional", "hash"},
    {"std", "utility/functional", "functional",
     "function move_only_function invoke invoke_r=invoke bind bind_front bind_back=bind_front ref "
     "cref=ref reference_wrapper mem_fn not_fn greater less equal_to plus minus multiplies "
     "divides"},
    {"std", "utility/format", "format",
     "format format_to format_to_n formatted_size vformat vformat_to make_format_args formatter "
     "format_error basic_format_string format_string=basic_format_string"},
    {"std", "io", "print", "print println vprint_unicode vprint_nonunicode"},
    {"std", "io", "iostream", "cout cin cerr clog wcout=cout wcin=cin wcerr=cerr wclog=clog"},
    {"std", "io", "ostream", "ostream=basic_ostream basic_ostream"},
    {"std", "io", "istream", "istream=basic_istream basic_istream"},
    {"std", "io", "fstream",
     "fstream=basic_fstream ifstream=basic_ifstream ofstream=basic_ofstream basic_fstream "
     "basic_ifstream basic_ofstream"},
    {"std", "io", "sstream",
     "stringstream=basic_stringstream ostringstream=basic_ostringstream "
     "istringstream=basic_istringstream basic_stringstream basic_istringstream "
     "basic_ostringstream"},
    {"std", "io/manip", "ostream", "endl flush ends"},
    {"std", "io/manip", "iomanip", "setw setprecision setfill hex=hex fixed=fixed"},
    {"std", "io/c", "cstdio",
     "printf fprintf=printf snprintf=printf puts fopen fclose fread fwrite"},
    {"std", "thread", "thread", "thread jthread"},
    {"std", "thread", "mutex",
     "lock_guard mutex recursive_mutex scoped_lock unique_lock timed_mutex call_once once_flag "
     "lock try_lock"},
    {"std", "thread", "shared_mutex", "shared_mutex shared_lock shared_timed_mutex"},
    {"std", "thread", "condition_variable", "condition_variable condition_variable_any cv_status"},
    {"std", "thread", "future",
     "async launch future shared_future promise packaged_task future_status"},
    {"std", "thread", "stop_token", "stop_token stop_source stop_callback"},
    {"std", "thread", "semaphore", "counting_semaphore binary_semaphore=counting_semaphore"},
    {"std", "thread", "*", "latch barrier"},
    {"std::this_thread", "thread", "thread", "get_id yield sleep_for sleep_until"},
    {"std", "atomic", "atomic",
     "atomic atomic_flag atomic_ref memory_order atomic_thread_fence atomic_signal_fence"},
    {"std::filesystem", "filesystem", "filesystem",
     "path exists absolute canonical weakly_canonical=canonical relative current_path "
     "create_directory create_directories=create_directory copy copy_file remove remove_all=remove "
     "rename file_size directory_entry directory_iterator recursive_directory_iterator "
     "is_regular_file is_directory status filesystem_error temp_directory_path"},
    {"std::chrono", "chrono", "chrono",
     "duration time_point system_clock steady_clock high_resolution_clock utc_clock year_month_day "
     "year month day weekday hh_mm_ss seconds=duration minutes=duration hours=duration "
     "days=duration milliseconds=duration microseconds=duration nanoseconds=duration"},
    {"std::chrono", "chrono/duration", "chrono", "duration_cast floor ceil round"},
    {"std::chrono", "chrono/time_point", "chrono", "time_point_cast"},
    {"std", "algorithm", "algorithm",
     "sort stable_sort is_sorted partial_sort nth_element find find_if=find find_if_not=find "
     "find_first_of find_end count count_if=count for_each for_each_n all_of=all_any_none_of "
     "any_of=all_any_none_of none_of=all_any_none_of lower_bound upper_bound binary_search "
     "equal_range transform copy copy_if=copy copy_n copy_backward move move_backward min max "
     "minmax min_element max_element minmax_element equal mismatch lexicographical_compare "
     "swap_ranges reverse rotate shuffle=random_shuffle fill fill_n generate generate_n replace "
     "replace_if=replace remove remove_if=remove unique unique_copy partition stable_partition "
     "partition_point merge includes set_difference set_union set_intersection "
     "set_symmetric_difference clamp search search_n next_permutation prev_permutation make_heap "
     "push_heap pop_heap sort_heap is_heap"},
    {"std", "algorithm", "numeric",
     "accumulate iota reduce inner_product transform_reduce adjacent_difference partial_sum "
     "inclusive_scan exclusive_scan"},
    {"std", "numeric", "numeric", "gcd lcm midpoint"},
    {"std", "numeric/math", "cmath",
     "abs fabs sqrt cbrt exp log log2 pow fma hypot sin cos tan asin acos atan atan2 floor ceil "
     "round trunc fmod isfinite isnan isinf"},
    {"std", "numeric", "complex", "complex"},
    {"std", "numeric/random", "random",
     "random_device mersenne_twister_engine mt19937=mersenne_twister_engine "
     "uniform_int_distribution uniform_real_distribution normal_distribution"},
    {"std", "types", "bit", "endian"},
    {"std", "numeric", "bit",
     "bit_cast byteswap has_single_bit rotl rotr popcount countl_zero countr_zero bit_width "
     "bit_floor bit_ceil"},
    {"std", "iterator", "iterator",
     "begin end cbegin=begin cend=end rbegin rend size ssize=size empty data prev next advance "
     "distance back_inserter inserter make_move_iterator iterator_traits reverse_iterator "
     "move_iterator input_iterator output_iterator forward_iterator bidirectional_iterator "
     "random_access_iterator contiguous_iterator"},
    {"std", "types", "limits", "numeric_limits"},
    {"std", "types", "type_traits",
     "integral_constant is_same is_integral is_floating_point is_class is_enum is_void is_pointer "
     "is_array is_const is_reference is_convertible is_base_of is_constructible "
     "is_trivially_copyable enable_if conditional remove_cv remove_cvref remove_reference "
     "remove_pointer common_type decay void_t underlying_type type_identity "
     "invoke_result=result_of is_invocable"},
    {"std", "concepts", "concepts",
     "same_as derived_from convertible_to common_with integral signed_integral unsigned_integral "
     "floating_point assignable_from swappable destructible constructible_from "
     "default_initializable move_constructible copy_constructible equality_comparable "
     "totally_ordered movable copyable semiregular regular invocable regular_invocable=invocable "
     "predicate relation equivalence_relation strict_weak_order"},
    {"std", "coroutine", "coroutine",
     "coroutine_handle coroutine_traits suspend_always suspend_never noop_coroutine"},
    {"std", "coroutine", "generator", "generator"},
    {"std", "error", "exception",
     "exception current_exception rethrow_exception exception_ptr terminate"},
    {"std", "error", "stdexcept",
     "runtime_error logic_error invalid_argument out_of_range overflow_error length_error "
     "domain_error"},
    {"std", "error", "system_error", "system_error error_code error_condition errc"},
    {"std", "regex", "regex",
     "regex=basic_regex basic_regex regex_match regex_search regex_replace smatch=match_results "
     "match_results"},
    {"std::ranges", "algorithm/ranges", "algorithm",
     "sort stable_sort is_sorted partial_sort nth_element find find_if=find find_if_not=find count "
     "count_if=count for_each all_of=all_any_none_of any_of=all_any_none_of "
     "none_of=all_any_none_of transform copy copy_if=copy min max minmax_element lower_bound "
     "upper_bound binary_search reverse remove remove_if=remove unique equal contains starts_with "
     "ends_with"},
    {"std::ranges", "ranges", "ranges",
     "range view viewable_range input_range output_range forward_range bidirectional_range "
     "random_access_range contiguous_range sized_range common_range borrowed_range begin end size "
     "data empty subrange iota_view filter_view transform_view take_view drop_view split_view "
     "join_view reverse_view zip_view"},
    {"std::views", "ranges", "ranges",
     "iota=iota_view filter=filter_view transform=transform_view take=take_view drop=drop_view "
     "split=split_view join=join_view reverse=reverse_view zip=zip_view enumerate=enumerate_view "
     "keys=keys_view values=values_view all=all_view"},
    {"", "language", "",
     "auto decltype constexpr consteval constinit requires constraints concept=constraints "
     "namespace classes lambda modules export=modules import=modules structured_binding templates "
     "template=templates coroutines co_await=coroutines co_yield=coroutines co_return=coroutines "
     "nullptr noexcept noexcept_spec dynamic_cast static_cast reinterpret_cast const_cast friend "
     "virtual override final alignof alignas sizeof static_assert return for if switch while "
     "typename=dependent_name"}};
inline constexpr Group member_groups[] = {
    {"std::vector", "container/vector", "vector",
     "vector at operator[]=operator_at data size capacity max_size empty reserve shrink_to_fit "
     "resize assign push_back pop_back emplace_back emplace insert erase clear swap begin end "
     "front back append_range insert_range assign_range"},
    {"std::array", "container/array", "array",
     "at operator[]=operator_at front back data begin end size empty fill swap"},
    {"std::span", "container/span", "span",
     "span at operator[]=operator_at data size size_bytes empty subspan first last begin end front "
     "back"},
    {"std::deque", "container/deque", "deque",
     "at operator[]=operator_at size empty front back push_back pop_back push_front pop_front "
     "emplace_back emplace_front insert erase begin end clear"},
    {"std::list", "container/list", "list",
     "begin end size empty front back push_front push_back pop_front pop_back splice sort merge "
     "remove unique insert erase"},
    {"std::map", "container/map", "map",
     "map at operator[]=operator_at contains find count lower_bound upper_bound insert "
     "insert_or_assign try_emplace emplace erase size empty clear begin end"},
    {"std::unordered_map", "container/unordered_map", "unordered_map",
     "at operator[]=operator_at contains find count insert insert_or_assign try_emplace emplace "
     "erase size empty clear begin end reserve rehash load_factor"},
    {"std::set", "container/set", "set",
     "contains find count lower_bound upper_bound insert emplace erase size empty clear begin end"},
    {"std::unordered_set", "container/unordered_set", "unordered_set",
     "contains find count insert emplace erase size empty clear begin end"},
    {"std::string", "string/basic_string", "string",
     "at operator[]=operator_at data c_str size length=size empty front back begin end clear "
     "insert erase push_back pop_back append compare starts_with ends_with contains find rfind "
     "substr replace resize reserve"},
    {"std::string_view", "string/basic_string_view", "string_view",
     "at operator[]=operator_at data size length=size empty front back begin end remove_prefix "
     "remove_suffix compare starts_with ends_with contains find rfind substr"},
    {"std::optional", "utility/optional", "optional",
     "value value_or has_value=operator_bool operator*=operator_star_ reset emplace swap transform "
     "and_then or_else"},
    {"std::expected", "utility/expected", "expected",
     "value value_or has_value=operator_bool operator*=operator_star_ error error_or emplace "
     "transform transform_error and_then or_else"},
    {"std::variant", "utility/variant", "variant", "index emplace swap valueless_by_exception"},
    {"std::shared_ptr", "memory/shared_ptr", "memory",
     "get reset swap use_count operator*=operator_star_"},
    {"std::unique_ptr", "memory/unique_ptr", "memory",
     "get reset swap release get_deleter operator*=operator_star_"},
    {"std::weak_ptr", "memory/weak_ptr", "memory", "lock expired reset use_count swap"},
    {"std::thread", "thread/thread", "thread",
     "join joinable detach get_id native_handle hardware_concurrency swap"},
    {"std::jthread", "thread/jthread", "thread",
     "join joinable detach get_id request_stop get_stop_token get_stop_source"},
    {"std::atomic", "atomic/atomic", "atomic",
     "load store exchange compare_exchange_weak=compare_exchange "
     "compare_exchange_strong=compare_exchange fetch_add fetch_sub wait notify_one notify_all "
     "is_lock_free"},
    {"std::mutex", "thread/mutex", "mutex", "lock try_lock unlock"},
    {"std::condition_variable", "thread/condition_variable", "condition_variable",
     "wait wait_for wait_until notify_one notify_all"},
    {"std::filesystem::path", "filesystem/path", "filesystem",
     "filename extension stem parent_path replace_extension string c_str=native empty "
     "is_absolute=is_absrel is_relative=is_absrel lexically_normal"},
    {"std::chrono::duration", "chrono/duration", "chrono", "count min max zero"},
    {"std::chrono::steady_clock", "chrono/steady_clock", "chrono", "now"},
    {"std::chrono::system_clock", "chrono/system_clock", "chrono", "now to_time_t from_time_t"},
    {"std::source_location", "utility/source_location", "source_location",
     "current line column file_name function_name"},
    {"std::numeric_limits", "types/numeric_limits", "limits",
     "min max lowest epsilon infinity quiet_NaN"}};

namespace {
using View = std::string_view;
constexpr auto base = "https://en.cppreference.com/w/";
constexpr auto edition = "html-book-20250209.tar.xz";
constexpr auto release = "https://github.com/PeterFeicht/cppreference-doc/releases/download/"
                         "v20250209/html-book-20250209.tar.xz";
constexpr auto digest = "ac50671a1f52d7f0ab0911d14450eb35e8c2f812edd0e426b2cd1e3d9db91d6f";
constexpr size_t max_book = 96u * 1024 * 1024;
constexpr size_t max_tags = 12u * 1024 * 1024;
constexpr size_t max_article = 4u * 1024 * 1024;

struct Synopsis {
    View name, description, example;
};
// The fallback text and examples are written for CX. Only a selected local
// document can contribute a cppreference excerpt.
constexpr Synopsis summaries[] = {
    {"std::vector",
     "Own a resizable sequence with contiguous storage. Growth can invalidate pointers and "
     "iterators.",
     "std::vector<int> values{1, 2, 3};"},
    {"std::vector::push_back",
     "Append a copy or move a value to the end. Reallocation invalidates all iterators.",
     "values.push_back(42);"},
    {"std::vector::emplace_back", "Construct an element at the end from the supplied arguments.",
     "points.emplace_back(3, 4);"},
    {"std::vector::reserve", "Request capacity for growth without changing the number of elements.",
     "values.reserve(256);"},
    {"std::vector::resize",
     "Change the element count, constructing or destroying elements as needed.",
     "values.resize(16);"},
    {"std::vector::size", "Read the number of live elements in the vector.",
     "auto count = values.size();"},
    {"std::array", "Store a fixed number of same-type elements directly in the object.",
     "std::array<int, 3> samples{2, 4, 6};"},
    {"std::span",
     "Refer to a contiguous sequence without owning it. The elements must outlive the view.",
     "std::span<const int> window{values};"},
    {"std::mdspan", "Interpret a block of elements through a multidimensional index mapping.", ""},
    {"std::map", "Keep unique keys ordered by a comparator and associate each with a value.",
     "std::map<int, double> prices;"},
    {"std::unordered_map",
     "Look up values by hashed keys. Use find or contains for a lookup without insertion.",
     "std::unordered_map<int, int> counts;"},
    {"std::set", "Maintain ordered unique keys.", "std::set<int> seen;"},
    {"std::string", "Own and manipulate a sequence of char values.", "std::string name = \"Ada\";"},
    {"std::string_view", "Borrow a sequence of characters. The data need not be null terminated.",
     "std::string_view label = \"ready\";"},
    {"std::optional", "Represent either a value or an empty state.",
     "std::optional<int> answer = 42;"},
    {"std::expected", "Return a value on success or an error object on failure.",
     "std::expected<int, int> result = std::unexpected(7);"},
    {"std::variant", "Store one of a fixed list of alternative types.",
     "std::variant<int, double> number{42};"},
    {"std::visit", "Invoke a visitor for the active alternatives of one or more variants.",
     "std::visit(visitor, number);"},
    {"std::unique_ptr", "Own a resource exclusively and release it through its deleter.",
     "auto item = std::make_unique<int>(42);"},
    {"std::shared_ptr", "Share a resource lifetime among multiple owners.",
     "auto item = std::make_shared<int>(42);"},
    {"std::weak_ptr",
     "Refer to a shared resource without extending its lifetime. Use lock to acquire an owner.",
     ""},
    {"std::make_unique", "Allocate and construct a value under exclusive ownership.",
     "auto item = std::make_unique<int>(42);"},
    {"std::make_shared", "Construct a value and return a shared owner.",
     "auto item = std::make_shared<int>(42);"},
    {"std::move",
     "Cast an expression to an xvalue so a move overload can be selected. The cast itself "
     "transfers no data.",
     "auto target = std::move(source);"},
    {"std::forward",
     "Preserve the caller's value category when passing a forwarding reference onward.",
     "f(std::forward<T>(value));"},
    {"std::exchange", "Replace a value and return its former value.",
     "auto old = std::exchange(counter, 0);"},
    {"std::pair", "Store two values that can have different types.",
     "std::pair<int, int> point{3, 4};"},
    {"std::tuple",
     "Group a fixed set of values and access them by compile-time index or unique type.",
     "auto point = std::make_tuple(3, 4);"},
    {"std::sort", "Order a random-access range in place. Equal elements can change relative order.",
     "std::sort(values.begin(), values.end());"},
    {"std::stable_sort", "Sort a range while preserving the relative order of equivalent elements.",
     "std::stable_sort(values.begin(), values.end());"},
    {"std::find", "Return the first iterator equal to the requested value, or the end iterator.",
     "auto pos = std::find(values.begin(), values.end(), 42);"},
    {"std::transform", "Write the results of applying an operation to an output range.",
     "std::transform(first, last, out, op);"},
    {"std::lower_bound",
     "Find the first element that does not compare less than the requested value in a partitioned "
     "range.",
     ""},
    {"std::accumulate", "Fold a range into an initial value from left to right.",
     "auto total = std::accumulate(first, last, 0);"},
    {"std::ranges::sort",
     "Sort a random-access range. Supply a projection to select the key to compare.",
     "std::ranges::sort(values);"},
    {"std::ranges::find", "Find a matching element using an optional projection.",
     "auto pos = std::ranges::find(values, 42);"},
    {"std::views::filter", "Visit only the elements which satisfy a predicate.",
     "auto evens = values | std::views::filter([](int x){ return x % 2 == 0; });"},
    {"std::views::transform", "Compute each projected value lazily as it is read.",
     "auto doubles = values | std::views::transform([](int x){ return 2*x; });"},
    {"std::format", "Build a string by formatting arguments at replacement fields.",
     "auto s = std::format(\"value = {}\", 42);"},
    {"std::print", "Write formatted text to standard output or another destination.",
     "std::print(\"{}\", 42);"},
    {"std::println", "Write formatted text followed by a newline.", "std::println(\"{}\", 42);"},
    {"std::cout", "Write characters to the standard output stream.", "std::cout << 42 << '\\n';"},
    {"std::cin", "Read characters from the standard input stream.", "std::cin >> value;"},
    {"std::thread", "Run a callable on a separate thread. Join or detach it before destruction.",
     ""},
    {"std::jthread", "Manage a thread that requests cooperative stop and joins at destruction.",
     ""},
    {"std::mutex", "Serialize access to a resource. Prefer a scoped lock for exception safety.",
     "std::lock_guard guard(mutex);"},
    {"std::atomic",
     "Access one shared object with atomic operations and an explicit or default memory order.",
     "std::atomic<int> count{0};"},
    {"std::filesystem::path",
     "Represent a path and manipulate its components without opening the file.",
     "std::filesystem::path p{\"data.txt\"};"},
    {"std::chrono::duration",
     "Represent elapsed time as a tick count and a compile-time tick period.",
     "std::chrono::milliseconds delay{20};"},
    {"std::chrono::steady_clock", "Measure intervals with a clock that never runs backwards.",
     "auto start = std::chrono::steady_clock::now();"},
    {"std::source_location", "Capture file, line, column and function information at a call site.",
     "auto where = std::source_location::current();"},
    {"std::same_as", "Constrain two types to be identical.",
     "static_assert(std::same_as<int, int>);"},
    {"std::is_same", "Test whether two types denote the same type, including cv-qualification.",
     "static_assert(std::is_same_v<int, int>);"},
    {"constexpr",
     "Allow constant evaluation of a function or require a constant initializer for a variable.",
     "constexpr int square(int x) { return x * x; }"},
    {"consteval",
     "Require an immediate function invocation to produce a constant expression in its required "
     "context.",
     ""},
    {"decltype", "Determine the type of an expression without evaluating it.",
     "using Result = decltype(f());"},
    {"requires", "Express constraints for a template or test a set of requirements.",
     "template<class T> concept Sized = requires(T x) { x.size(); };"}};
struct Link {
    string name, path, header, section;
    bool tag = false;
};
using Links = std::vector<Link>;

bool safe_path(const string &p) {
    return p.starts_with("cpp/") && p.size() <= 512 && !p.contains("..") && !p.contains("//") &&
           !p.ends_with('/') &&
           p.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                               "0123456789_/.-+=*~") == string::npos;
}
void include(Links &links, Link link) {
    if (!safe_path(link.path) || link.name.size() > 256 || links.size() >= 300)
        return;
    for (auto &existing : links)
        if (existing.name == link.name && existing.path == link.path)
            return;
    links.push_back(std::move(link));
}
string page_path(const string &path) { return "reference/en/" + path + ".html"; }
void fallback(const Query &query, Links &links) {
    auto visit = [&](const Group &group, bool member) {
        bool type_trait = group.header == "type_traits";
        string parent(group.scope);
        if (member && (parent == "std::string" || parent == "std::string_view") &&
            query.name.starts_with("std::basic_string"))
            parent.insert(5, "basic_");
        std::istringstream stream{string(group.names)};
        string token;
        while (stream >> token) {
            auto eq = token.find('=');
            string leaf = token.substr(0, eq);
            string path = "cpp/" + string(group.folder) + "/" +
                          (eq == string::npos ? leaf : token.substr(eq + 1));
            string name = parent.empty() ? leaf : parent + "::" + leaf;
            string header = group.header == "*" ? leaf : string(group.header);
            if (type_trait && ((leaf.starts_with("is_") && query.leaf == leaf + "_v") ||
                               (!leaf.starts_with("is_") && query.leaf == leaf + "_t")))
                name += leaf.starts_with("is_") ? "_v" : "_t";
            if (query.matches(name))
                include(links, {name, path, header,
                                member           ? "Member"
                                : parent.empty() ? "Language"
                                                 : "Standard library"});
            if (!header.empty() && query.name == "<" + header + ">")
                include(links, {query.name, "cpp/header/" + header, header, "Header"});
        }
    };
    for (auto &group : standard_groups)
        visit(group, false);
    for (auto &group : member_groups)
        visit(group, true);
}

string decode(View raw) {
    string result;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '&') {
            auto end = raw.substr(i, 14).find(';');
            if (end != View::npos) {
                auto key = raw.substr(i, end + 1);
                char ch = key == "&lt;"     ? '<'
                          : key == "&gt;"   ? '>'
                          : key == "&amp;"  ? '&'
                          : key == "&quot;" ? '"'
                          : key == "&apos;" ? '\''
                          : key == "&nbsp;" ? ' '
                                            : '\0';
                if (key.starts_with("&#") && key.size() > 3) {
                    bool hex = key[2] == 'x';
                    unsigned number = 0;
                    auto last = key.data() + key.size() - 1;
                    auto [pos, err] =
                        std::from_chars(key.data() + (hex ? 3 : 2), last, number, hex ? 16 : 10);
                    if (err == std::errc{} && pos == last && number >= 32 && number < 127)
                        ch = static_cast<char>(number);
                }
                if (ch) {
                    result += ch;
                    i += end;
                    continue;
                }
            }
        }
        if (raw.substr(i, 2) == "\xc2\xa0") {
            result += " ";
            ++i;
        } else
            result += raw[i];
    }
    return result;
}

string field(View xml, const string &tag) {
    auto open = "<" + tag + ">";
    auto begin = xml.find(open);
    if (begin == View::npos)
        return {};
    auto start = begin + open.size();
    auto end = xml.find("</" + tag + ">", start);
    return end == View::npos ? string{} : trim(decode(xml.substr(start, end - start)));
}
template <typename F> void each(View xml, const string &tag, F callback) {
    string open = "<" + tag, close = "</" + tag + ">";
    for (size_t pos = 0; (pos = xml.find(open, pos)) != View::npos;) {
        auto end = xml.find(close, pos + open.size());
        if (end == View::npos)
            fail("reference-book", "incomplete Doxygen tag file");
        callback(xml.substr(pos, end - pos));
        pos = end + close.size();
    }
}
void tags(View xml, const Query &query, Links &links) {
    if (xml.empty())
        return;
    if (!xml.contains("<tagfile") || xml.contains("<!DOCTYPE") || xml.contains("<!ENTITY"))
        fail("reference-book",
             "expected a cppreference Doxygen tag file without external entities");
    auto link = [&](const string &name, string path, const string &kind) {
        if (!query.matches(name))
            return;
        if (path.starts_with("reference/en/"))
            path.erase(0, 13);
        if (path.ends_with(".html"))
            path.resize(path.size() - 5);
        include(links, {name, path, {}, kind, true});
    };
    each(xml, "compound", [&](View compound) {
        auto top = compound.substr(0, compound.find("<member"));
        auto name = field(top, "name");
        if (name.empty() || name.size() > 256)
            return;
        if (top.contains("kind=\"file\"")) {
            link("<" + name + ">", field(top, "filename"), "Header");
            return;
        }
        if (name != "std" && !name.starts_with("std::"))
            return;
        link(name, field(top, "filename"), "Standard library");
        if (query.qualified && !query.name.starts_with(name + "::"))
            return;
        each(compound, "member", [&](View member) {
            auto id = field(member, "name");
            if (id == query.leaf)
                link(name + "::" + id, field(member, "anchorfile"), "Standard library");
        });
    });
}

string plain(View html) {
    string out;
    for (size_t i = 0; i < html.size() && out.size() < 8192;) {
        if (html[i] != '<') {
            out += html[i++];
            continue;
        }
        auto end = html.find('>', i);
        if (end == View::npos)
            break;
        auto tag = html.substr(i + 1, end - i - 1);
        tag = tag.substr(0, tag.find_first_of(" \r\n\t"));
        i = end + 1;
        if (tag == "script" || tag == "style" || tag == "noscript") {
            auto close = "</" + string(tag) + ">";
            auto where = html.find(close, i);
            if (where == View::npos)
                break;
            i = where + close.size();
        }
        if (tag.starts_with("br") || tag == "/p" || tag == "/div" || tag == "/td")
            out += ' ';
    }
    return normalized(decode(out));
}
string summary(View html) {
    // Skip navigation and the declaration table before reading the first
    // descriptive paragraph. No page resources or links are followed.
    size_t start = html.find("class=\"t-dcl-begin\"");
    if (start != View::npos) {
        auto table = html.find("</table>", start);
        start = table == View::npos ? start : table + 8;
    } else {
        auto heading = html.find("</h1>");
        start = heading == View::npos ? 0 : heading + 5;
    }
    auto p = html.find("<p>", start), list = html.find("<div class=\"t-li1\">", start);
    if (list != View::npos && list < p) {
        auto end = html.find("</div>", list);
        if (end != View::npos) {
            auto s = plain(html.substr(list, end - list));
            if (s.starts_with("1) "))
                s.erase(0, 3);
            if (s.size() > 15)
                return bounded(s, 420);
        }
    }
    for (int attempt = 0; p != View::npos && attempt < 8; ++attempt) {
        auto end = html.find("</p>", p);
        if (end == View::npos)
            break;
        auto result = plain(html.substr(p, end - p));
        if (!result.empty())
            return bounded(result, 420);
        p = html.find("<p>", end + 4);
    }
    return {};
}

bool is_tag(View name) {
    return name == "cppreference-doxygen-web.tag.xml" ||
           name == "cppreference-doxygen-local.tag.xml";
}
struct Pages {
    string xml;
    std::map<string, string> articles;
    std::map<string, Path> local_pages;
    size_t bytes = 0;
    void save(const string &name, string data) {
        if (is_tag(name)) {
            if (xml.empty() || name == "cppreference-doxygen-web.tag.xml")
                xml = std::move(data);
        } else {
            bytes += data.size();
            if (bytes > 20u * 1024 * 1024)
                fail("reference-book", "pages for this query exceed 20 MiB. Qualify the symbol.");
            articles.emplace(name, std::move(data));
        }
    }
};
std::set<string> pages(const Links &links, const Pages &book) {
    std::set<string> names;
    for (const auto &entry : links) {
        auto name = page_path(entry.path);
        if (!book.articles.contains(name))
            names.insert(std::move(name));
    }
    return names;
}

void read_archive(const Path &file, Pages &book, const Links &links, bool need_tags) {
    auto names = pages(links, book);
    if (names.empty() && !need_tags)
        return;
    // Consume named regular entries in memory. Neither filenames from the
    // archive nor links become filesystem paths.
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(),
                                                                  archive_read_free);
    auto a = reader.get();
    auto bad = [&]() {
        fail("reference-book", "invalid or unsupported cppreference HTML book archive");
    };
    if (!a || archive_read_support_filter_xz(a) != ARCHIVE_OK ||
        archive_read_support_format_zip(a) != ARCHIVE_OK ||
        archive_read_support_format_tar(a) != ARCHIVE_OK)
        bad();
#ifdef _WIN32
    if (archive_read_open_filename_w(a, file.c_str(), 65536) != ARCHIVE_OK)
#else
    if (archive_read_open_filename(a, file.c_str(), 65536) != ARCHIVE_OK)
#endif
        bad();
    archive_entry *entry = nullptr;
    size_t count = 0, total = 0;
    for (;;) {
        auto status = archive_read_next_header(a, &entry);
        if (status == ARCHIVE_EOF)
            break;
        if (status != ARCHIVE_OK || ++count > 30000)
            bad();
        if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_symlink(entry) ||
            archive_entry_hardlink(entry))
            continue;
        auto raw = archive_entry_pathname(entry);
        if (!raw || archive_entry_size(entry) < 0 || archive_entry_size(entry) > 64 * 1024 * 1024)
            bad();
        total += static_cast<size_t>(archive_entry_size(entry));
        if (total > 640u * 1024 * 1024)
            bad();
        string name(raw);
        if (name.starts_with("./"))
            name.erase(0, 2);
        if (!names.contains(name) && !(need_tags && is_tag(name)))
            continue;
        size_t limit = is_tag(name) ? max_tags : max_article;
        if (static_cast<size_t>(archive_entry_size(entry)) > limit)
            bad();
        string data;
        std::array<char, 65536> buffer{};
        for (;;) {
            auto n = archive_read_data(a, buffer.data(), buffer.size());
            if (!n)
                break;
            if (n < 0 || static_cast<size_t>(n) > limit - data.size())
                bad();
            data.append(buffer.data(), static_cast<size_t>(n));
        }
        if (data.size() != static_cast<size_t>(archive_entry_size(entry)))
            bad();
        book.save(name, std::move(data));
        names.erase(name);
        if (!need_tags && names.empty())
            break;
    }
    if (archive_read_close(a) != ARCHIVE_OK)
        bad();
}

string checked(const Path &base_dir, const Path &file, size_t limit) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file) || fs::file_size(file) > limit ||
        !inside(base_dir, file))
        fail("reference-book", "invalid, oversized or out-of-tree reference document");
    return read(file);
}
void folder(const Path &root, Pages &book, const Query &query, Links &links) {
    if (book.xml.empty())
        for (auto name : {"cppreference-doxygen-web.tag.xml", "cppreference-doxygen-local.tag.xml"}) {
            if (fs::is_regular_file(root / name)) {
                book.xml = checked(root, root / name, max_tags);
                break;
            }
        }
    tags(book.xml, query, links);
    for (auto &article : pages(links, book)) {
        for (auto name : {article, article.substr(10), article.substr(13)}) {
            auto file = root / path(name);
            if (fs::is_regular_file(file)) {
                book.save(article, checked(root, file, max_article));
                book.local_pages.emplace(article, file);
                break;
            }
        }
    }
}

Path location(Index &index, bool offline, const Links &links, bool &pinned) {
    auto supplied = index.request.book.empty() ? env("CX_CPPREFERENCE") : index.request.book;
    if (!supplied.empty()) {
        auto local = fs::absolute(path(supplied)).lexically_normal();
        if (!fs::exists(local) || fs::is_symlink(local))
            fail("reference-book", "expected a cppreference book, directory or Doxygen tag file");
        return local;
    }
    // A refresh is the only network path. The URL does not depend on the
    // expression, project, package, compiler, local source or current directory.
    bool public_query = index.query.name.starts_with("std::") || !links.empty() ||
                        index.request.source == "cppreference";
    if (!public_query && index.query.qualified)
        return {};
    if (fs::is_symlink(index.root / ".cx") || fs::is_symlink(index.root / ".cx/reference") ||
        fs::is_symlink(index.root / ".cx/reference" / edition))
        fail("reference-book", "the documentation cache must not be a symbolic link");
    auto cache = local(index.root, ".cx/reference/" + string(edition), "reference cache");
    pinned = true;
    if (index.request.refresh && !offline && public_query) {
        Temp stage;
        auto to = stage.dir / "book.tar.xz";
        auto curl = tool("curl");
        index.online = true;
        auto status = run_process(curl, {"--disable",
                                         "--silent",
                                         "--show-error",
                                         "--fail",
                                         "--location",
                                         "--max-redirs",
                                         "5",
                                         "--proto",
                                         "=https",
                                         "--proto-redir",
                                         "=https",
                                         "--connect-timeout",
                                         "12",
                                         "--max-time",
                                         "90",
                                         "--max-filesize",
                                         "8000000",
                                         "--output",
                                         u8(to),
                                         "--url",
                                         release},
                                  stage.dir);
        if (status.status || !fs::is_regular_file(to) || fs::file_size(to) > 8000000)
            fail("reference-fetch", "could not refresh the public reference book. Retry with "
                                    "--offline to use a cached copy or CX's built-in index.");
        auto data = read(to);
        if (hash(data) != digest)
            fail("integrity", "the public cppreference book failed SHA-256 verification");
        write(cache, data);
    }
    if (!fs::exists(cache))
        return {};
    if (fs::is_symlink(cache) || !fs::is_regular_file(cache) || fs::file_size(cache) > 8000000 ||
        file_hash(cache) != digest)
        fail("integrity", "damaged cppreference book. Use --refresh to replace the cached copy.");
    return cache;
}
} // namespace

void standard_library(Index &index, bool offline) {
    Links links;
    fallback(index.query, links);
    bool pinned = false;
    auto file = location(index, offline, links, pinned);
    Pages book;
    Json metadata = {{"kind", "builtin"}};
    if (!file.empty()) {
        metadata["file"] = reference::relative(index.root, file);
        metadata["uri"] = citation::uri(file);
        metadata["origin"] = pinned ? "verified-cache" : "supplied";
        if (fs::is_directory(file)) {
            folder(file, book, index.query, links);
            metadata["kind"] = "directory";
        } else if (file.extension() == ".xml") {
            book.xml = checked(file.parent_path(), file, max_tags);
            folder(file.parent_path(), book, index.query, links);
            metadata["kind"] = "doxygen";
        } else {
            if (!fs::is_regular_file(file) || fs::file_size(file) > max_book)
                fail("reference-book", "expected an HTML book archive of at most 96 MiB");
            read_archive(file, book, links, true);
            auto before = links.size();
            tags(book.xml, index.query, links);
            if (links.size() != before)
                read_archive(file, book, links, false);
            metadata["kind"] = pinned ? "cache" : "archive";
            metadata["sha256"] = pinned ? string(digest) : file_hash(file);
            if (pinned) {
                metadata["release"] = release;
                metadata["edition"] = "20250209";
            }
        }
        if (!book.xml.empty())
            metadata["tagSha256"] = hash(book.xml);
    }
    index.stats["cppreference"] = metadata;
    for (auto &link : links) {
        string body, example;
        for (auto &item : summaries)
            if (item.name == link.name) {
                body = item.description;
                example = item.example;
                break;
            }
        string url = base + link.path + ".html";
        Json info = {{"header", link.header.empty() ? "" : "<" + link.header + ">"},
                     {"example", example},
                     {"index", link.tag ? "doxygen" : "builtin"}};
        Json source = {{"kind", "cppreference"}, {"url", url},
                       {"jump", {{"kind", "url"}, {"uri", url}}}};
        auto page = page_path(link.path);
        if (auto found = book.articles.find(page); found != book.articles.end()) {
            auto &article = found->second;
            auto excerpt = summary(article);
            source["book"] = metadata;
            source["page"] = page;
            source["sha256"] = hash(article);
            if (auto local = book.local_pages.find(page); local != book.local_pages.end())
                source["jump"] = {{"kind", "file"}, {"uri", citation::uri(local->second)}};
            else
                source["jump"] = {{"kind", "archive-member"}, {"uri", metadata.at("uri")},
                                  {"member", page}};
            source["attribution"] = "cppreference.com contributors";
            source["licenseUrl"] = "https://en.cppreference.com/w/Cppreference:Copyright";
            if (!excerpt.empty()) {
                info["excerpt"] = excerpt;
                if (body.empty())
                    body = excerpt;
            }
        } else if (link.tag)
            source["book"] = metadata;
        if (body.empty()) {
            if (link.section == "Header")
                body = "Standard header " + link.name + ".";
            else if (link.header.empty())
                body = "C++ reference page for " + link.name + ".";
            else
                body = "Include <" + link.header + "> to use " + link.name + ".";
        }
        index.add(link.name, link.section, "", body, std::move(source), info);
    }
}
} // namespace cx::reference
