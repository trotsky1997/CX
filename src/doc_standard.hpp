// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string_view>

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
} // namespace cx::reference
