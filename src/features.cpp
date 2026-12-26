#include "cx.hpp"
#include <iostream>
#include "cross.hpp"
#include "wasm.hpp"
#include "parallel.hpp"
#include "inputs.hpp"
#include <sstream>
#include <algorithm>

namespace cx {
namespace {
struct Trial {
    string name, standard, source, consumer;
    Strings gcc_flags;
    string revision;
    string reject{};
    Strings diagnostics{};
};
const std::vector<Trial> &experiments() {
    static const std::vector<Trial> probes = {
        {"std.expected",
         "c++23",
         "#include <expected>\nint main(){std::expected<int,int> v(23);return *v!=23;}",
         {},
         {},
         {}},
        {"std.print",
         "c++23",
         "#include <print>\nint main(){std::println(\"{}\",23);}",
         {},
         {"-lstdc++exp"},
         {}},
        {"explicit-object",
         "c++23",
         "struct S{int f(this S){return 1;}};int main(){return S{}.f()-1;}",
         {},
         {},
         {}},
        {"named-modules",
         "c++23",
         "export module probe;\nexport int answer(){return 42;}",
         "import probe;\nint main(){return answer()!=42;}",
         {},
         {}},
        {"pack-indexing",
         "c++26",
         "template<class... T>using First=T...[0]; int main(){First<int,long>x=0;return x;}",
         {},
         {},
         {}},
        {"reflection",
         "c++26",
         "#include <meta>\nstatic_assert(std::meta::is_type(^^int));int main(){}",
         {},
         {"-freflection"},
         "P2996R13"},
        {"annotations",
         "c++26",
         "#include <meta>\nstruct [[=7]] T {};\n"
         "static_assert(std::meta::annotations_of(^^T).size()==1);\n"
         "static_assert(std::meta::extract<int>(std::meta::annotations_of(^^T)[0])==7);int "
         "main(){}",
         {},
         {"-freflection"},
         {}},
        {"importedAnnotations",
         "c++26",
         "module;\n#include <meta>\nexport module probe;\nexport struct [[=7]] T {};",
         "#include <meta>\nimport "
         "probe;\nstatic_assert(std::meta::annotations_of(^^T).size()==1);\n"
         "static_assert(std::meta::extract<int>(std::meta::annotations_of(^^T)[0])==7);int "
         "main(){}",
         {"-freflection"},
         {}},
        {"contracts",
         "c++26",
         "int f(int x) pre(x>=0) {return x;}\nint main(){return f(0);}",
         {},
         {"-fcontracts", "-fcontract-evaluation-semantic=enforce"},
         {}},
        {"break-label",
         "c++29",
         "int main(){int k=0; outer:for(;;)for(;;){if(++k==3) break outer;continue outer;} return "
         "k!=3;}",
         {},
         {},
         "P3568R4"},
        {"octal-prefix",
         "c++29",
         "static_assert(0o7'77==511);int main(){return 0O52!=42;}",
         {},
         {},
         "P0085R5"},
        {"embed-offset",
         "c++29",
         "constexpr unsigned char data[]={\n#embed \"cx.dat\" offset(1) limit(2)\n};\nint "
         "main(){return sizeof(data)!=2||data[0]!='b'||data[1]!='c';}",
         {},
         {},
         "P3540R3"},
        {"deduced-defaulted",
         "c++29",
         "struct A{int i;auto& operator=(const A&)=default;auto operator==(const "
         "A&)const=default;};int main(){A a{1},b{2};return !((a=b)==b);}",
         {},
         {},
         "P2952R5"},
        {"defaulted-postfix",
         "c++29",
         "struct A{int n;void operator++(){++n;}auto operator++(int)=default;};int main(){A "
         "a{2};return a++.n!=2||a.n!=3;}",
         {},
         {},
         "P3668R4"},
        {"template-pack-index",
         "c++29",
         "template<class T>struct A{};template<template<class>class... T>using "
         "First=T...[0]<long>;static_assert(__is_same(First<A>,A<long>));int main(){}",
         {},
         {},
         "P3670R4"},
        {"virtual-contracts",
         "c++29",
         "int seen=0;bool mark(int n){seen=10*seen+n;return true;}struct B{virtual int "
         "f()pre(mark(1)) post(mark(4))=0;};struct D:B{int f()override "
         "pre(mark(2))post(mark(3)){return 2;}};int call(B&b){return b.f();}int main(){D d;return "
         "call(d)!=2||seen!=1234;}",
         {},
         {"-fcontracts", "-fcontract-evaluation-semantic=enforce"},
         "P3097R3"},
        {"designated-base",
         "c++29",
         "struct B{int x;};struct D:B{int y;};int main(){D d{.x=40,.y=2};return d.x+d.y!=42;}",
         {},
         {},
         "P2287R6"},
        {"template-linkage",
         "c++29",
         "extern \"C\"{template<class T>T id(T n){return n;}}int main(){return id(3)!=3;}",
         {},
         {},
         "P2243R0"},
        {"optional.get_ptr",
         "c++29",
         "#include <optional>\nint main(){std::optional<int> v=42;std::optional<int&> b(*v);return "
         "b.get_ptr()!=v.get_ptr();}",
         {},
         {},
         "P4189R0"},
        {"ranges.slice",
         "c++29",
         "#include <ranges>\nint main(){auto "
         "s=std::views::iota(0,10)|std::views::slice(2,5);return s[0]!=2||s[2]!=4;}",
         {},
         {},
         "P3216R6"},
        {"ranges.any_view",
         "c++29",
         "#include <ranges>\nint main(){int ns[]={1,2};std::ranges::any_view<int> v=ns;int "
         "s=0;for(int x:v)s+=x;return s!=3;}",
         {},
         {},
         "P3411R7"},
        {"hazard-pointer-cohort",
         "c++29",
         "#include <hazard_pointer>\nint n=0;struct "
         "A:std::hazard_pointer_obj_base<A>{A(){}~A(){++n;}};int "
         "main(){{std::hazard_pointer_cohort c;(new A)->retire_to_cohort(c);}return n!=1;}",
         {},
         {"-pthread"},
         "P3427R9"},
        {"clmul",
         "c++29",
         "#include <numeric>\n#include <simd>\nstatic_assert(std::clmul(3u,3u)==5u);int "
         "main(){std::simd::vec<unsigned,4> a(3u);return std::clmul(a,a)[0]!=5;}",
         {},
         {},
         "P3642R8"},
        {"simd.iota",
         "c++29",
         "#include <simd>\nstatic_assert(std::simd::iota<std::simd::vec<int,4>>[3]==3);int "
         "main(){}",
         {},
         {},
         "P3319R6"},
        {"expected.has_error",
         "c++29",
         "#include <expected>\nint main(){std::expected<void,int> e(std::unexpect,123);return "
         "!e.has_error()||e.error()!=123;}",
         {},
         {},
         "P3798R1"},
        {"ranges.at",
         "c++29",
         "#include <ranges>\nstatic_assert(std::views::iota(3,7).at(1)==4);int main(){}",
         {},
         {},
         "P3052R2"},
        {"format.error_code",
         "c++29",
         "#include <system_error>\n#include <format>\nint main(){return "
         "std::format(\"{:?}\",std::error_code())!=\"\\\"system:0\\\"\";}",
         {},
         {},
         "P3395R6"},
        {"format.floating",
         "c++29",
         "#include <charconv>\n#include <format>\nint main(){return std::format(\"{} "
         "{}\",1e5,1e7f)!=\"100000 1e+07\";}",
         {},
         {},
         "P3505R4"},
        {"hazard-pointer-batch",
         "c++29",
         "#include <hazard_pointer>\n#include <array>\nint "
         "main(){std::array<std::hazard_pointer,2> h;std::make_hazard_pointer_batch(h);return "
         "h[0].empty()||h[1].empty();}",
         {},
         {"-pthread"},
         "P3428R4"},
        {"shift",
         "c++29",
         "#include <bit>\n#include <simd>\nstatic_assert(std::shr(-2,32)==-1);int main(){return "
         "std::shl(std::simd::vec<int,2>(2),-1)[0]!=1;}",
         {},
         {},
         "P3793R2"},
        {"mdspan.copy",
         "c++29",
         "#include <algorithm>\n#include <mdspan>\nint main(){int x[]={1,2,3,4},y[4]{};using "
         "V=std::mdspan<int,std::extents<int,2,2>>;std::copy(V(x),V(y));std::fill(V(x),5);return "
         "y[3]!=4||x[0]!=5;}",
         {},
         {},
         "P3242R4"},
        {"bit.permute",
         "c++29",
         "#include <bit>\nstatic_assert(std::bit_compress(5u,5u)==3u && "
         "std::bit_expand(3u,5u)==5u);int main(){}",
         {},
         {},
         "P3104R6"},
        {"simd.permute-bits",
         "c++29",
         "#include <simd>\nusing "
         "V=std::simd::vec<unsigned,4>;static_assert(std::bit_repeat(V(3u),4)[0]==0x33333333u);int "
         "main(){return std::bit_compress(V(5u),5u)[0]!=3u;}",
         {},
         {},
         "P3772R2"},
        {"map.lookup",
         "c++29",
         "#include <map>\n#include <flat_map>\n#include <unordered_map>\ntemplate<class T>bool "
         "f(){T m{{1,2}};auto hit=m.lookup(1);if(!hit||m.lookup(2))return false;*hit=3;return "
         "m.at(1)==3;}int main(){return "
         "!(f<std::map<int,int>>()&&f<std::unordered_map<int,int>>()&&f<std::flat_map<int,int>>());"
         "}",
         {},
         {},
         "P3091R6"},
        {"pointer.tag",
         "c++29",
         "#include <memory>\nconstexpr bool f(){int x=42;std::pointer_tag_pair<int*,2> "
         "p(&x,3);return p.tag()==3&&p.pointer()==&x;}static_assert(f());int main(){return !f();}",
         {},
         {},
         "P3125R6"},
        {"thread.attributes",
         "c++29",
         "#include <thread>\nint main(){int i=0;{std::jthread "
         "t(std::jthread::stack_size_hint(0),std::jthread::name_hint(\"cx.probe\"),[&]{i=1;});}"
         "return i!=1;}",
         {},
         {"-pthread"},
         "P2019R9"},
        {"private-module-fragment",
         "c++23",
         "export module probe;\nexport struct State;\nexport State* open();\nexport int "
         "read(State*);\nmodule :private;\nstruct State {int n;};\nState* open(){static State "
         "s{42};return &s;}\nint read(State* s){return s->n;}",
         "import probe;\ntemplate<class T> concept "
         "Complete=requires{sizeof(T);};\nstatic_assert(!Complete<State>);\nint main(){return "
         "read(open())!=42;}",
         {},
         "P1103R3"},
        {"template-parameters",
         "c++26",
         "#include <concepts>\ntemplate<class T> inline constexpr int "
         "bytes=sizeof(T);\ntemplate<template<class> concept P,template<class> auto V,P "
         "T>\nconstexpr auto result(T){return "
         "V<T>;}\nstatic_assert(result<std::integral,bytes>(3)==sizeof(int));\nint main(){return "
         "result<std::integral,bytes>(char{})!=1;}",
         {},
         {},
         "P2841R7"},
        {"std.hive",
         "c++26",
         "#include <hive>\nint main(){std::hive<int> h{1,2};auto it=h.begin();auto p=&*it;for(int "
         "i=3;i<1024;++i)h.insert(i);return &*it!=p||*p!=1;}",
         {},
         {},
         "P0447R28"},
        {"std.execution",
         "c++26",
         "#include <execution>\nnamespace ex=std::execution;\nint main(){auto "
         "r=std::this_thread::sync_wait(ex::just(21)|ex::then([](int n){return 2*n;}));return "
         "!r||std::get<0>(*r)!=42;}",
         {},
         {"-pthread"},
         "P2300R10"},
        {"std.linalg",
         "c++26",
         "#include <linalg>\nint main(){double a[]{1,2,3},b[]{2,3,4};using "
         "V=std::mdspan<double,std::extents<int,3>>;return std::linalg::dot(V(a),V(b))!=20.;}",
         {},
         {},
         "P1673R13"},
        {"std.simd",
         "c++26",
         "#include <simd>\nint main(){std::simd::vec<int,4> a(3);return "
         "std::simd::reduce(a+a)!=24;}",
         {},
         {},
         "P1928R15"},
        {"simd.complex",
         "c++26",
         "#include <simd>\n#include <complex>\nint main(){using "
         "V=std::simd::vec<float,4>;std::simd::vec<std::complex<float>,4> z(V(3.f),V(4.f));return "
         "std::norm(z)[0]!=25.f;}",
         {},
         {},
         "P2663R7"},
        {"ranges.generate_random",
         "c++26",
         "#include <random>\nint main(){unsigned a[3]{};std::mt19937 x(42),y(42);auto "
         "p=std::ranges::generate_random(a,x);return p!=a+3||a[0]!=y()||a[1]!=y()||a[2]!=y();}",
         {},
         {},
         "P1068R11"},
        {"ranges.reserve_hint",
         "c++26",
         "#include <ranges>\nint main(){auto "
         "v=std::views::iota(1,8)|std::views::take(3);static_assert(std::ranges::approximately_"
         "sized_range<decltype(v)>);return std::ranges::reserve_hint(v)!=3;}",
         {},
         {},
         "P2846R6"},
        {"ranges.parallel",
         "c++26",
         "#include <execution>\n#include <algorithm>\nint main(){int x[]{1,2,3,4},y[2]{};auto "
         "r=std::ranges::copy(std::execution::par,x,y);return r.in!=x+2||r.out!=y+2||y[1]!=2;}",
         {},
         {"-pthread"},
         "P3179R9"},
        {"atomic.reductions",
         "c++26",
         "#include <atomic>\nint main(){std::atomic<int> "
         "n{9};n.store_add(35);n.store_sub(2);n.store_min(43);return n.load()!=42;}",
         {},
         {},
         "P3111R8"},
        {"constexpr.atomic",
         "c++26",
         "#include <atomic>\nconstexpr int f(){std::atomic<int> x{2};x.fetch_add(40);return "
         "x.load();}\nstatic_assert(f()==42);int main(){return f()!=42;}",
         {},
         {},
         "P3309R3"},
        {"constexpr.containers",
         "c++26",
         "#include <map>\n#include <list>\nconstexpr int f(){std::map<int,int> "
         "m{{2,4}};std::list<int> x{1,2,3};x.pop_back();m[1]=38;return "
         "m.at(x.front())+m.at(x.back());}\nstatic_assert(f()==42);int main(){return f()!=42;}",
         {},
         {},
         "P3372R3"},
        {"constexpr.memory",
         "c++26",
         "#include <memory>\nconstexpr bool f(){auto "
         "p=std::make_shared<int>(21);std::weak_ptr<int> q=p;auto r=q.lock();return "
         "p.use_count()==2&&*r+*p==42;}\nstatic_assert(f());int main(){return !f();}",
         {},
         {},
         "P3037R6"},
        {"std.rcu",
         "c++26",
         "#include <rcu>\nint main(){auto& "
         "d=std::rcu_default_domain();d.lock();d.unlock();std::rcu_synchronize();}",
         {},
         {"-pthread"},
         "P2545R4"},
        {"std.hazard_pointer",
         "c++26",
         "#include <hazard_pointer>\n#include <atomic>\nstruct "
         "N:std::hazard_pointer_obj_base<N>{int value=42; N(){}};\nint main(){std::atomic<N*> "
         "p(new N{});auto h=std::make_hazard_pointer();N* n=h.protect(p);int "
         "v=n->value;h.reset_protection();p.exchange(nullptr)->retire();return v!=42;}",
         {},
         {"-pthread"},
         "P2530R3"},
        {"compound-noexcept",
         "c++29",
         R"cpp(template<class F, bool MustNotThrow>
concept CanCall = requires(F f) { { f() } noexcept(MustNotThrow); };
struct Checked { int operator()() const noexcept { return 42; } };
struct Other { void operator()() const {} };
static_assert(CanCall<Checked, true> && CanCall<Other, false> && !CanCall<Other, true>);
int main(){return Checked{}() != 42;})cpp",
         {},
         {},
         "P3822R2"},
        {"coroutine-dual-return",
         "c++23",
         R"cpp(#include <coroutine>
struct Task {
    static inline int result = 0;
    struct promise_type {
        Task get_return_object() { return {}; }
        std::suspend_never initial_suspend() noexcept { return {}; }
        std::suspend_never final_suspend() noexcept { return {}; }
        void return_void() noexcept { result = 1; }
        void return_value(int x) noexcept { result = x; }
        void unhandled_exception() noexcept { result = -1; }
    };
};
Task perform(bool has_value) {
    if (has_value) co_return 42;
    co_return;
}
int main() {
    perform(false);
    if (Task::result != 1) return 1;
    perform(true);
    return Task::result != 42;
})cpp",
         {},
         {},
         "P3950R1"},
        {"transparent-using-reflection",
         "c++26",
         R"cpp(namespace api {
inline namespace version { constexpr int read(){return 42;} }
using version::read;
}
static_assert(^^api::read == ^^api::version::read);
int main() { return api::read() != 42; })cpp",
         {},
         {"-freflection"},
         "P4466R2",
         R"cpp(namespace storage { int value; }
namespace facade { using storage::value; }
constexpr auto alias = ^^facade::value;)cpp",
         {"using-declaration", "cannot be applied"}},
        {"consteval-only-values",
         "c++26",
         R"cpp(struct Type { decltype(^^int) value; };
constexpr Type tag{^^long};
static_assert(tag.value == ^^long);
int main(){ Type runtime{}; (void)runtime; })cpp",
         {},
         {"-freflection"},
         "P4101R1",
         R"cpp(struct Type { decltype(^^int) value; };
Type escaped{^^long};)cpp",
         {"consteval-only value"}},
        {"library-structural-types",
         "c++26",
         R"cpp(#include <span>
#include <tuple>
#include <string_view>
template<auto Key> struct Token { static constexpr auto value = Key; };
inline constexpr char word[] = "cx";
inline constexpr int digits[] = {4,2};
using Name = Token<std::string_view{word, 2}>;
using Slice = Token<std::span{digits}>;
using Parts = Token<std::tuple{4,2}>;
static_assert(Name::value == "cx" && Slice::value[1] == 2 && std::get<0>(Parts::value) == 4);
int main() {return Slice::value.size() != Name::value.size();})cpp",
         {},
         {},
         "P3861R1"},
        {"lambda-lexical-order",
         "c++23",
         R"cpp(int main(){
    int x=1, y=2, z=3;
    auto check = [z,x,y]{return &z < &x && &x < &y;};
    return !check();
})cpp",
         {},
         {},
         "P3847R1"},
        {"defaulted-assignment-signature",
         "c++29",
         R"cpp(struct Item { int id; Item& operator=(const Item&) & = default; };
int main(){Item a{0};a=Item{42};return a.id!=42;})cpp",
         {},
         {},
         "P2953R5",
         R"cpp(struct Item { int id; Item& operator=(const Item&) && = default; };)cpp",
         {"defaulted", "expected signature"}},
        {"nothrow-deallocation",
         "c++29",
         R"cpp(struct Storage { static void operator delete(void*) noexcept; };
static_assert(noexcept(Storage::operator delete(nullptr)));
int main(){})cpp",
         {},
         {},
         "P3424R2",
         R"cpp(struct Storage { static void operator delete(void*) noexcept(false); };)cpp",
         {"deallocation function", "possibly throwing"}},
        {"enforced-contract-label",
         "c++26",
         R"cpp(#include <contracts>
int checks;
bool count(int value){++checks;return value==42;}
int answer(int x)
    pre<std::contracts::controls::enforced>(count(x))
    post<std::contracts::controls::enforced>(result: count(result))
{
    contract_assert<std::contracts::controls::enforced>(count(x));
    return x;
}
int main(){return answer(42)!=42 || checks!=3;})cpp",
         {},
         {"-fcontracts", "-fcontract-evaluation-semantic=ignore"},
         "P4451R2"},
        {"required-intptr",
         "c++29",
         R"cpp(#include <cstdint>
#include <type_traits>
static_assert(std::is_signed_v<std::intptr_t> && std::is_unsigned_v<std::uintptr_t>);
int main(){
    int x=42;
    void* p=&x;
    auto bits = reinterpret_cast<std::uintptr_t>(p);
    return reinterpret_cast<void*>(bits) != p;
})cpp",
         {},
         {},
         "P3248R5"},
        {"named-escape-aliases",
         "c++23",
         R"cpp(static_assert(U'\N{NBSP}' == 0xA0 && U'\N{HIGH OCTET PRESET}' == 0x81);
int main(){})cpp",
         {},
         {},
         "P3733R1"},
        {"scheduler-allocator",
         "c++26",
         R"cpp(#include <execution>
#include <memory>
namespace ex = std::execution;
struct Environment {
    std::allocator<long> query(ex::get_allocator_t) const noexcept {return {};}
};
struct Override : Environment {
    using Environment::query;
    std::allocator<int> query(ex::get_scheduler_allocator_t) const noexcept {return {};}
};
static_assert(noexcept(ex::get_scheduler_allocator(Environment{})));
static_assert(std::same_as<decltype(ex::get_scheduler_allocator(Environment{})),std::allocator<long>>);
static_assert(std::same_as<decltype(ex::get_scheduler_allocator(Override{})),std::allocator<int>>);
int main(){})cpp",
         {},
         {"-pthread"},
         "P4453R1"},
        {"math-identifiers",
         "c++23",
         R"cpp(constexpr int ∂x=3, Δ₁=39;
static_assert(\u2202x+\u0394\u2081==42);
int main(){return ∂x+Δ₁!=42;})cpp",
         {},
         {"-pedantic-errors"},
         "P3658R1",
         R"cpp(int ²x=42;)cpp",
         {"not valid at the start of an identifier"}},
        {"normalized-identifiers",
         "c++23",
         R"cpp(constexpr int é=42;
int main(){return \u00E9!=42;})cpp",
         {},
         {"-pedantic-errors"},
         "P1949R6",
         R"cpp(constexpr int e\u0301=42;)cpp",
         {"not in NFC"}},
        {"unicode-name",
         "c++23",
         R"cpp(constexpr int \N{GREEK SMALL LETTER PI}=42;
static_assert(U'\N{CJK UNIFIED IDEOGRAPH-4E2D}'==0x4e2d);
int main(){return π!=42;})cpp",
         {},
         {},
         "P2071R2",
         R"cpp(int k=U'\N{NO SUCH CHARACTER NAME}';)cpp",
         {"not a valid universal character"}},
        {"delimited-escapes",
         "c++23",
         R"cpp(static_assert('\x{2A}'==42 && '\o{52}'==42 && U'\u{1F600}'==0x1f600);
int main(){return "\x{2A}0"[1]!='0';})cpp",
         {},
         {},
         "P2290R3",
         R"cpp(int x='\x{}';)cpp",
         {"empty delimited escape sequence"}},
        {"floating-overflow",
         "c++23",
         R"cpp(#include <limits>
#include <cmath>
using L = std::numeric_limits<double>;
static_assert(L::is_iec559 && L::has_infinity);
static_assert(L::infinity()+1.0==L::infinity());
static_assert(-L::infinity()*1.0 < L::lowest());
static_assert(L::max()*1.0 == L::max());
int main(){
    volatile double value = L::max();
    double pos = value*2.0, neg = value*-2.0;
    return pos!=L::infinity() || neg!=-L::infinity() || !std::isnan(pos+neg);
})cpp",
         {},
         {},
         "P3899R3",
         R"cpp(#include <limits>
constexpr double invalid = std::numeric_limits<double>::max()*2.0;)cpp",
         {"not a constant expression"}},
        {"let-children",
         "c++29",
         R"cpp(#include <execution>
#include <concepts>
#include <memory>
#include <tuple>
#include <utility>
namespace ex=std::execution;
template<class Tag,class Sender> bool check(Sender sender) {
    auto& [tag, fn, child] = sender;
    static_assert(std::same_as<std::remove_cvref_t<decltype(tag)>,Tag>);
    static_assert(ex::sender<decltype(child)>);
    static_assert(!std::copy_constructible<decltype(fn)>);
    auto result=std::this_thread::sync_wait(std::move(sender));
    return result && *result == std::tuple{42};
}
int main(){
    auto plus=[v=std::make_unique<int>(40)](int& i) { return ex::just(i + *v); };
    auto recover=[v=std::make_unique<int>(6)](int& i) { return ex::just(i * *v); };
    auto resume=[v=std::make_unique<int>(42)] { return ex::just(*v); };
    if (!check<ex::let_value_t>(ex::let_value(ex::just(2),std::move(plus)))) return 1;
    if (!check<ex::let_error_t>(ex::let_error(ex::just_error(7),std::move(recover)))) return 2;
    return !check<ex::let_stopped_t>(ex::let_stopped(ex::just_stopped(),std::move(resume)));
})cpp",
         {},
         {"-pthread"},
         "P4354R0"},
        {"pointer-volatile-lifetime",
         "c++29",
         R"cpp(#include <memory>
#include <cstddef>
struct R { unsigned n; };
int main(){
    alignas(R) std::byte storage[sizeof(R)];
    auto* p = std::construct_at(reinterpret_cast<R*>(storage),R{7});
    R* volatile slot=p;
    std::destroy_at(p);
    auto q=std::construct_at(reinterpret_cast<R*>(storage),R{41});
    ++slot->n;
    unsigned n=q->n;
    std::destroy_at(q);
    return n!=42;
})cpp",
         {},
         {},
         "P2414R12"},
        {"integer-pointer-roundtrip",
         "c++29",
         R"cpp(#include <cstdint>
int exchange(int *a,int *b){
    auto x = reinterpret_cast<std::uintptr_t>(a);
    auto y = reinterpret_cast<std::uintptr_t>(b);
    x ^= y; y ^= x; x ^= y;
    *reinterpret_cast<int*>(x) = 40;
    *reinterpret_cast<int*>(y) = 2;
    return *a+*b;
}
int main(){
    int a=7,b=9;
    return exchange(&a,&b)!=42 || a!=2 || b!=40;
})cpp",
         {},
         {},
         "P2434R5"},
        {"invalid-pointer-transport",
         "c++29",
         R"cpp(#include <atomic>
#include <bit>
#include <cstdint>
int main(){
    auto p = new int(42);
    auto before=std::bit_cast<std::uintptr_t>(p);
    delete p;
    std::atomic<int*> storage{p};
    auto copy=storage.exchange(nullptr);
    auto after=std::bit_cast<std::uintptr_t>(copy);
    return before!=after || storage.load()!=nullptr;
})cpp",
         {},
         {},
         "P3347R6"},
        {"constant-wrapper-core",
         "c++29",
         R"cpp(#include <type_traits>
#include <utility>
static_assert(__cpp_lib_constant_wrapper >= 202606L);
template<int N> constexpr int unwrap(std::constant_wrapper<N>){return N;}
static_assert(unwrap(std::cw<40> + std::cw<2>) == 42);
int main(){return unwrap(std::cw<42>) != 42;})cpp",
         {},
         {},
         "P4206R0",
         R"cpp(#include <utility>
constexpr auto label = std::cw<"cx">;)cpp",
         {"string literal"}},
        {"signed-char-stream-warning",
         "c++29",
         R"cpp(#include <sstream>
int main(){std::ostringstream s;s<<static_cast<int>(42);return s.str()!="42";})cpp",
         {},
         {"-Werror=deprecated-declarations"},
         "P3154R3",
         R"cpp(#include <ostream>
void write(std::ostream& o){o<<static_cast<signed char>(42);})cpp",
         {"deprecated", "signed char"}},
        {"pattern-matching",
         "c++29",
         "constexpr int f(int x){ return match (x) { case 0 => 42; case _ => 1; }; "
         "}\nstatic_assert(f(0)==42 && f(5)==1);\nint main(){return f(0)!=42;}",
         {},
         {"-fpattern-matching"},
         "P2688R7"}};
    return probes;
}
// An expected failure must point at the test program and describe the
// requested rule. A missing compiler, a bad flag or a crash is never proof.
bool rejected_for(const internal::ProcessResult &result, const Strings &diagnostics) {
    if (result.status != 1 || diagnostics.empty())
        return false;
    auto log = result.err + "\n" + result.out;
    if (log.contains("internal compiler error") || log.contains("fatal error:") ||
        log.contains("PLEASE submit a bug report") || log.contains("Stack dump:"))
        return false;
    std::istringstream lines(log);
    string line;
    bool matched = false;
    while (std::getline(lines, line)) {
        const auto pos = line.find(": error: ");
        if (pos == string::npos)
            continue;
        const auto message = line.substr(pos + 9);
        if (!line.starts_with("reject.cpp:") || message.starts_with("#error") ||
            !std::all_of(diagnostics.begin(), diagnostics.end(),
                         [&](const auto &part) { return message.contains(part); }))
            return false;
        matched = true;
    }
    return matched;
}
Json try_feature(const Compiler &cc, const Trial &t, const Path &root, bool fresh,
                 const string &driverHash) {
    Temp scratch;
    const bool modules = !t.consumer.empty();
    Strings common = {"-std=" + t.standard, "-Werror", "-fdiagnostics-color=never"}, libs;
    wasm_compile(cc, common);
    for (auto &f : t.gcc_flags) {
        if (cc.wasm && f == "-lstdc++exp")
            continue;
        if (f.starts_with("-l") || f == "-pthread")
            libs.push_back(f);
        if (f == "-pthread" || f.starts_with("-Werror=") || (!f.starts_with("-l") && !cc.clang))
            common.push_back(f);
    }
    if (modules && !cc.clang)
        common.emplace_back("-fmodules");
    auto cache = "capability/" +
                 hash(Json::array({"probe-v6", t.name, t.revision, cc.data(), u8(cc.exe),
                                   windows_cross(cc) ? windows_runner_key() : "", driverHash,
                                   host().id, common, libs, t.source, t.consumer, t.reject,
                                   t.diagnostics, env("LC_ALL"), env("LANG"),
                                   env("CPLUS_INCLUDE_PATH"), env("CPATH"), env("LIBRARY_PATH")})
                          .dump());
    if (!root.empty() && !fresh) {
        auto old = load_snapshot(root, cache);
        if (old.is_object() && old.value("status", "") == "pass") {
            bool valid = true;
            for (auto &[filename, digest] : old.at("inputs").items()) {
                if (!fs::is_regular_file(path(filename)) ||
                    file_hash(path(filename)) != digest.get<string>()) {
                    valid = false;
                    break;
                }
            }
            if (valid && old.contains("headers")) {
                for (auto &[filename, digest] : old.at("headers").items())
                    if (!fs::is_regular_file(path(filename)) ||
                        file_hash(path(filename)) != digest.get<string>()) {
                        valid = false;
                        break;
                    }
                old.erase("headers");
            }
            if (valid) {
                old["cached"] = true;
                return old;
            }
        }
    }
    if (t.name == "embed-offset")
        write(scratch.dir / "cx.dat", "abcd");
    Json out = {{"feature", t.name},        {"mode", t.standard},
                {"tested", "compile"},      {"status", "unsupported"},
                {"cached", false},          {"arguments", Json::array()},
                {"checks", Json::array()},  {"evidence", "representative-program"},
                {"inputs", Json::object()}, {"probeId", cache.substr(11)}};
    if (!t.revision.empty())
        out["reference"] = t.revision;
    const auto probe_file = windows_cross(cc)        ? Path("run.exe")
                            : cc.target_root.empty() ? binary("run")
                                                     : Path("run");
    const auto probe_path = scratch.dir / probe_file;
    auto step = [&](const Path &exe, Strings args, const string &label) {
        out["arguments"].push_back(args);
        out["tested"] = label;
        auto program = exe;
        if (cc.wasm && exe == probe_path) {
            Options probe;
            probe.target = cc.wasm->target;
            probe.target_root = cc.target_root;
            probe.timeout = 15;
            auto command = wasm_job(exe, args, probe);
            program = command.first;
            args = std::move(command.second);
            out["execution"] = "wasmtime";
        } else if (windows_cross(cc) && exe == probe_path) {
            out["execution"] = target_runner("windows-x64-gnu");
            if (out["execution"] == "unavailable") {
                out["reason"] = "compiled and linked but no Windows runner is available";
                out["tested"] = "compile+link";
                return false;
            }
            stage_pe_runtime(cc, exe);
            std::tie(program, args) = windows_command(exe, args, {});
        } else if (!cc.target_root.empty() && exe == probe_path) {
            program = cc.target_root / "bin/qemu-aarch64-static";
            args.insert(args.begin(),
                        {"-L", u8(cc.target_root / "usr/aarch64-linux-gnu"), u8(exe)});
            out["execution"] = "qemu-aarch64";
        }
        auto result = run_process(program, args, scratch.dir);
        out["checks"].push_back({{"step", label}, {"exitCode", result.status}});
        if (result.status) {
            out["reason"] = trim(result.err.empty() ? result.out : result.err).substr(0, 3000);
            out["exitCode"] = result.status;
            return false;
        }
        return true;
    };
    bool cacheable = true;
    Json header_inputs = Json::object();
    auto record_inputs = [&](const string &name) {
        auto depfile = scratch.dir / name;
        if (!cacheable || !fs::is_regular_file(depfile)) {
            cacheable = false;
            return;
        }
        auto files = dependencies(depfile, scratch.dir);
        cacheable = !files.empty();
        std::istringstream stream(files);
        string filename;
        while (std::getline(stream, filename)) {
            auto file = path(filename);
            if (file.parent_path() == scratch.dir || header_inputs.contains(filename))
                continue;
            if (!fs::is_regular_file(file)) {
                cacheable = false;
                break;
            }
            header_inputs[filename] = file_hash(file);
        }
    };
    auto compile = [&](bool provider, const string &source) {
        auto name = provider ? "probe.cppm" : "main.cpp";
        write(scratch.dir / name, source + "\n");
        Strings args = common;
        if (modules && cc.clang) {
            if (provider)
                args.insert(args.end(), {"-x", "c++-module", "-fmodule-output=probe.pcm"});
            else
                args.push_back("-fmodule-file=probe=probe.pcm");
        }
        args.insert(args.end(), {"-c", name, "-o", provider ? "probe.o" : "main.o"});
        // Record the headers actually read, including any SDK overlay. GCC
        // module dependency rules are not conventional single-target depfiles.
        bool collect = !root.empty() && !modules;
        if (collect)
            args.insert(args.end(), {"-MD", "-MF", "trial.d", "-MT", "main.o"});
        if (!step(cc.exe, args,
                  provider  ? "compile provider"
                  : modules ? "compile importer"
                            : "compile"))
            return false;
        if (collect)
            record_inputs("trial.d");
        return true;
    };
    if (modules && !compile(true, t.source))
        return out;
    if (!compile(false, modules ? t.consumer : t.source))
        return out;
    Strings link = {"main.o", "-o", u8(probe_file)};
    if (std::find(common.begin(), common.end(), "-fcontracts") != common.end())
        link.emplace_back("-fcontracts");
    if (modules)
        link.push_back("probe.o");
    link.insert(link.end(), libs.begin(), libs.end());
    wasm_link(cc, link, false);
    if (!step(cc.exe, link, "compile+link"))
        return out;
    if (!step(probe_path, {}, "compile+link+run"))
        return out;
    if (!t.reject.empty()) {
        write(scratch.dir / "reject.cpp", t.reject + "\n");
        auto args = common;
        // Ordinary warnings must not turn an accepted language extension
        // into an apparent rejection. Preserve targeted -Werror=... tests.
        std::erase(args, "-Werror");
        args.insert(args.end(), {"-fsyntax-only", "reject.cpp"});
        if (!root.empty())
            args.insert(args.end(), {"-MD", "-MF", "reject.d", "-MT", "reject.o"});
        out["arguments"].push_back(args);
        auto failure = run_process(cc.exe, args, scratch.dir);
        bool matched = rejected_for(failure, t.diagnostics);
        out["tested"] = "compile+link+run+reject";
        out["checks"].push_back({{"step", "reject invalid program"},
                                 {"exitCode", failure.status},
                                 {"expected", "reject"},
                                 {"matched", matched},
                                 {"diagnostics", t.diagnostics}});
        if (!matched) {
            out["reason"] =
                failure.status == 0
                    ? "compiler accepted the negative example"
                    : "expected rejection for " + join(t.diagnostics, " / ") + ", got: " +
                          trim(failure.err.empty() ? failure.out : failure.err).substr(0, 2500);
            out["exitCode"] = failure.status;
            return out;
        }
        if (!root.empty())
            record_inputs("reject.d");
    }
    out["status"] = "pass";
    if (!root.empty()) {
        auto meta = cc.std_module.parent_path();
        if (!meta.empty() && fs::is_regular_file(meta / "meta"))
            out["inputs"][u8(meta / "meta")] = file_hash(meta / "meta");
        if (!meta.empty() && fs::is_regular_file(meta.parent_path() / "meta"))
            out["inputs"][u8(meta.parent_path() / "meta")] = file_hash(meta.parent_path() / "meta");
        if (cacheable) {
            auto snapshot = out;
            snapshot["headers"] = std::move(header_inputs);
            save_snapshot(root, cache, snapshot);
        }
    }
    return out;
}
Json evidence(const Compiler &cc, const std::set<string> &requirements, const Path &root, bool all,
              int jobs, bool refresh = false) {
    Json entries = Json::array();
    std::vector<const Trial *> selected;
    std::set<string> missing = requirements;
    for (auto &t : experiments()) {
        if (!all && !requirements.contains(t.name))
            continue;
        missing.erase(t.name);
        selected.push_back(&t);
    }
    if (!selected.empty()) {
        auto driver_hash = file_hash(cc.exe);
        std::vector<Json> rows(selected.size());
        // Each probe has a private work directory. Keep JSON order independent of scheduling.
        parallel_for(selected.size(), jobs, [&](size_t i) {
            const auto &trial = *selected[i];
            rows[i] = try_feature(cc, trial, root, refresh, driver_hash);
            rows[i]["required"] = requirements.contains(trial.name);
        });
        for (auto &row : rows)
            entries.push_back(std::move(row));
    }
    for (auto &f : missing)
        entries.push_back({{"feature", f},
                           {"required", true},
                           {"tested", "none"},
                           {"checks", Json::array()},
                           {"cached", false},
                           {"status", "unavailable"},
                           {"reason", "no registered probe for exactly this revision"}});
    return entries;
}
std::set<string> requested(const Plan &plan, bool host_tools = false) {
    std::set<string> features;
    for (auto &[id, n] : plan.nodes) {
        if (plan.target.id != host().id && n.is_host != host_tools)
            continue;
        if (!n.cfg.contains("requires"))
            continue;
        for (auto &[key, enabled] : n.cfg.at("requires").items()) {
            if (enabled.is_boolean() && enabled.get<bool>())
                features.insert(key);
            if (key == "proposals")
                for (auto &p : enabled) {
                    auto name = p.get<string>();
                    bool found = false;
                    for (auto &t : experiments())
                        if (t.revision == name) {
                            features.insert(t.name);
                            found = true;
                        }
                    if (!found)
                        features.insert(name);
                }
        }
    }
    return features;
}
} // namespace
std::pair<int, Strings> proposal_requirements(const string &id) {
    for (const auto &t : experiments()) {
        if (t.revision != id || id.empty())
            continue;
        Strings switches;
        for (const auto &flag : t.gcc_flags) {
            if (flag == "-freflection")
                switches.emplace_back("reflection");
            else if (flag == "-fcontracts")
                switches.emplace_back("contracts");
        }
        return {t.standard == "c++29" ? 29 : t.standard == "c++26" ? 26 : 23, switches};
    }
    return {};
}
void enforce_features(const Plan &plan, const Compiler &cc, const Options &opt) {
    auto require_for = [&](const Compiler &backend, bool host_tools) {
        auto required = requested(plan, host_tools);
        if (required.empty())
            return;
        auto proofs = evidence(backend, required, plan.root, false, opt.jobs);
        for (auto &p : proofs)
            if (p.at("status") != "pass") {
                auto name = p.at("feature").get<string>();
                fail("capability",
                     name + " " + p.value("reference", "") + " required on " + backend.family +
                         " " + backend.version + " (" + p.value("mode", "unavailable") + " / " +
                         p.at("tested").get<string>() + "): " + p.value("reason", "failed") +
                         "\nRun cx capabilities --compiler " + backend.family + " --json");
            }
        if (opt.command == "build" && verbose)
            std::cerr << "Verified  " << proofs.size() << " required feature probes\n";
    };
    require_for(cc, false);
    if (cc.generator)
        require_for(*cc.generator, true);
}
int capabilities(const Options &opt) {
    if (opt.list_probes) {
        Json probes = Json::array();
        for (const auto &t : experiments()) {
            if (opt.json) {
                Json row = {
                    {"feature", t.name}, {"mode", t.standard}, {"modules", !t.consumer.empty()}};
                row["requiresRejection"] = !t.reject.empty();
                if (!t.revision.empty())
                    row["reference"] = t.revision;
                probes.push_back(std::move(row));
            } else
                std::cout << t.name << "  " << t.standard
                     << (t.revision.empty() ? "" : "  " + t.revision) << "\n";
        }
        if (opt.json)
            std::cout << Json{{"schema", 1},
                         {"command", "capabilities"},
                         {"listed", true},
                         {"probes", probes}}
                        .dump(2)
                 << "\n";
        return 0;
    }
    Path dir = fs::current_path(), root;
    for (;;) {
        if (fs::is_regular_file(dir / "cx.toml")) {
            root = dir;
            break;
        }
        if (dir == dir.root_path())
            break;
        dir = dir.parent_path();
    }
    std::set<string> required;
    // Use the same compiler identity as check/build, including the selected
    // runtime and SDK modules. An explicit override can also probe other drivers.
    auto cc = [&]() -> Compiler {
        if (root.empty())
            return Compiler(opt.compiler, root, opt.target);
        Project p(fs::current_path());
        auto plan = plans(p, opt).at(0);
        required = requested(plan);
        root = p.root;
        if (!opt.compiler.empty()) {
            auto active = opt;
            active.compiler.clear();
            if (opt.compiler != choose_compiler(plan, active))
                return Compiler(opt.compiler, root, opt.target);
        }
        return compiler_for(plan, opt);
    }();
    if (!opt.probes.empty()) {
        const auto &catalog = experiments();
        for (auto &name : opt.probes) {
            bool matched = false;
            for (auto &t : catalog)
                if (name == t.name || (!t.revision.empty() && t.revision == name)) {
                    matched = true;
                    required.insert(t.name);
                }
            if (!matched)
                required.insert(name);
        }
    }
    auto data = evidence(cc, required, root, opt.probes.empty(), opt.jobs, !opt.reuse_probes);
    bool ok = true;
    size_t passed = 0, required_count = 0, unavailable = 0, cached = 0;
    for (auto &item : data) {
        passed += item.at("status") == "pass";
        cached += item.value("cached", false);
        required_count += item.at("required").get<bool>();
        unavailable += item.at("status") == "unavailable";
        if (item.at("required").get<bool>() && item.at("status") != "pass")
            ok = false;
        if (opt.json)
            continue;
        std::cout << item.at("status").get<string>() << "  " << item.at("feature").get<string>() << "  "
             << item.value("mode", "") << "  " << item.at("tested").get<string>()
             << (item.at("required").get<bool>() ? "  required" : "") << "\n";
        if (verbose && item.contains("reason"))
            std::cerr << "    " << item.at("reason").get<string>() << "\n";
    }
    if (opt.json)
        std::cout << Json{{"schema", 1},
                     {"compiler", cc.data()},
                     {"target", opt.target.empty() ? host().id : opt.target},
                     {"probes", data},
                     {"summary",
                      {{"total", data.size()},
                       {"required", required_count},
                       {"passed", passed},
                       {"cached", cached},
                       {"unavailable", unavailable},
                       {"unsupported", data.size() - passed - unavailable}}},
                     {"requiredSatisfied", ok},
                     {"analysis",
                      {{"resolvedCalls", cc.clang},
                       {"constexprTrace", false},
                       {"rejectedOverloads", false},
                       {"replay", "explicit inputs"}}}}
                    .dump(2)
             << "\n";
    return ok ? 0 : 1;
}
} // namespace cx
