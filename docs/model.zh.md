# cx.model　把 JSON 读成经过校验的 C++ 对象

`cx-model` 0.1.0 把成员描述、校验、序列化和 JSON Schema 放在同一个类型上。成功时，业务代码直接使用自己的结构体。失败时，一次拿到多处错误，字段名和下标保留各自的类型。运行程序无需 Python 或网络。

## 在 CX 项目里使用

在包含该包的 CX 发行目录下使用 `cx`。先在新建的项目里运行以下命令。

```sh
cx new account
cd account
cx add cx-model --offline --json
```

把 `src/main.cpp` 换成下面的内容，再运行 `cx run --locked --offline`。此例使用 C++23。除了静态函数，也可以在类型所属的命名空间定义 `constexpr auto cx_fields(std::type_identity<Account>)`，方便接入已有结构体。

```cpp
import std;
import cx.model;

struct Account {
    std::string handle;
    int level;
    static constexpr auto cx_fields() {
        using namespace cx::model;
        return fields(field<&Account::handle>("handle").length(2, 12),
                      field<&Account::level>("level").range(1, 40));
    }
};

int main() {
    auto r = cx::model::validate_json<Account>(R"({"handle":"Ada","level":4})");
    if (!r) return 1;
    std::cout << r->handle << " " << r->level << "\n";
    auto bad = cx::model::validate_json<Account>(R"({"level":81})");
    if (bad || bad.error().errors.size() != 2) return 2;
    std::cout << bad.error().json() << "\n";
}
```

第一行是 `Ada 4`。第二次输入缺少 `handle`，而 `level` 超出允许范围。输出包含 `missing` 和 `less_than_equal` 两个错误。

## 在有反射能力的 CXC 中省略字段清单

项目配置需要同时选择语言版本和反射能力。修改已有项目后执行 `cx lock --offline`，再用 `cx run --locked --offline`。`cx-model` 显式声明可以在 C++23、26 或 29 模式下重新构建。CX 以使用方的语言模式重新生成模块，锁文件记录最终选定的配置。其他库仍须明确声明兼容模式。

```toml
[package]
name = "model-team"
version = "0.1.0"
cpp = 29

[toolchain]
compiler = "cxc"
channel = "preview"

[requires]
reflection = true

[safety]
mode = "strict"

[dependencies]
cx-model = "^0.1.0"
```

```cpp
import std;
import cx.model;

struct Member {
    [[=cx::model::alias("displayName")]] [[=cx::model::length{2, 40}]]
    std::string name;
    [[=cx::model::bounds{1, 150}]] int age;
    [[=cx::model::defaulted]] std::optional<std::string> city;
};

struct Team {
    [[=cx::model::length{1, 8}]] std::vector<Member> members;
    [[=cx::model::bounds{1, 8}]] int seats;
    [[=cx::model::defaulted]] bool active = true;

    static void cx_validate(const Team& team, cx::model::issues& errors) {
        if (team.members.size() > static_cast<std::size_t>(team.seats))
            errors.add("seats", "capacity", "Not enough seats for the listed members");
    }
};

int main() {
    auto result = cx::model::validate_json<Team>(
        R"({"members":[{"displayName":"小满","age":23}],"seats":2})");
    if (!result) {
        std::cerr << result.error().json() << '\n';
        return 1;
    }
    auto text = cx::model::dump_json(result.value());
    if (!text) return 2;
    std::cout << text.value() << '\n';

    auto invalid = cx::model::validate_json<Team>(
        R"({"members":[{"displayName":"A","age":-1},{"age":"29"}],"seats":2})");
    if (invalid) return 3;
    std::cout << invalid.error().json() << '\n';
    std::cout << cx::model::schema_json<Team>() << '\n';
}
```

第一行是带默认值的规范 JSON，第二行有四个字段错误，第三行是 Schema。自动模式读取**没有基类的聚合体**中公开、有名字、可取地址的数据成员。位域、匿名成员和只读字段不符合要求。显式描述优先，只处理清单里列出的成员。

## 在其他构建系统使用

独立头文件压缩包已包含同版本的 `cx/json.hpp`。解压并进入 `cx-model-0.1.0`，用支持 C++23 标准库和 `std::expected` 的编译器编译。可直接修改 `example.cpp`。

```sh
c++ -std=c++23 -Iinclude example.cpp -o example
./example
c++ -std=c++23 -Iinclude test.cpp -o test
./test
```

头文件入口是 `#include <cx/model.hpp>`。同一个翻译单元使用头文件或模块其中一种入口。普通编译器下可使用显式描述，CXC Strict 的额外检查仅在启用相应模式时生效。

## 字段、类型和默认值

| 目的 | C++23 显式描述 | CXC 静态反射 |
| --- | --- | --- |
| 指定 JSON 名称 | `.alias("displayName")` | `[[=cx::model::alias("displayName")]]` |
| 闭区间与单侧限值 | `.range(1, 10)`、`.ge(1)`、`.le(10)` | `[[=cx::model::bounds{1, 10}]]` |
| 字符数或元素个数 | `.length(2, 20)` | `[[=cx::model::length{2, 20}]]` |
| 缺失时读取初始值 | `.defaulted()` | `[[=cx::model::defaulted]]` |
| 保持字段类型严格 | `.strict()` | `[[=cx::model::strict]]` |
| 为 Schema 写说明 | `.describe("Total seats")` | 使用显式描述 |

- `std::optional<T>` 允许 `null`。缺失的键仍然报错，直到声明 `defaulted`。默认值来自 `T{}`，缺失时也会校验。自定义构造函数必须初始化被读取的字段。
- 支持布尔、64 位以内整数、有限 `float` 和 `double`、UTF-8 字符串、嵌套记录、`std::vector`、`std::array`、字符串键的 `std::map` 和单层可空值。长度按 Unicode 码点计算。浮点数允许目标格式的舍入，超出范围或下溢到零会报错。
- 整数范围在转换前检查。严格整数拒绝布尔、字符串、小数形式和科学计数法。默认拒绝未知键和重复键。选择 `options{.types = typing::coerce, .extra_fields = extra::ignore}` 可读取符合 JSON 数字语法的短字符串和小写 `"true"`、`"false"`，并忽略额外字段。`strict` 可固定当前标量的类型要求。
- `cx_validate` 只在当前记录的字段校验通过后执行。可以用静态函数或由参数关联查找的自由函数。自定义错误使用稳定的非空编号，面向调用方的字段名应使用 JSON 别名。回调要自行避免泄露输入和抛出意外异常。

## 错误协议与资源限制

`validate_json<T>`、`validate<T>`、`dump` 和 `dump_json` 返回 `std::expected`。前两者接收字符串或 CX JSON 值，后两者在序列化前再次校验被修改的对象。不要在判断结果前读取 `value()`。

```json
{"format":"cx.model.errors/1","errors":[{"loc":["members",0,"age"],"type":"int_type","msg":"Expected an integer without a decimal point or exponent"}],"truncated":false}
```

`loc` 从根向下排列。字符串表示字段或 map 键，整数是从零开始的数组下标。语法错误可带字节偏移 `offset`。自动化读取 `type`、`loc` 和 `truncated`。默认消息不回显字段值，路径中的未知键和自定义消息可能含用户内容，日志系统仍应按需脱敏。

默认输入和序列化输出上限为 8 MiB，每个集合最多 100000 个元素，模型路径最多 64 层，最多收集 64 条错误。`max_errors` 最低为 1，模型深度最高为 128，底层 JSON 解析器另有自己的限制。输入首先解析成 JSON 树，集合长度在类型校验时检查，输出在序列化后检查大小。资源上限无法替代进程内存限制。

## 生成 Schema

`schema<T>()` 返回 JSON 值，`schema_json<T>()` 返回文本。生成器采用 JSON Schema 2020-12，重复记录和递归结构通过 `$ref` 复用。声明矛盾或字段别名冲突会在编译时报告。无效的初始值会让生成器抛出 `std::domain_error`。Schema 描述规范输出，无法完全表达 C++ 的跨字段回调、词法类型、浮点精度和资源限制。`x-cx-validator` 提醒调用方还需要运行 C++ 校验。

设计参考了 [reflect-cpp](https://github.com/munich-data-engineering/reflect-cpp) 的类型映射和 [Pydantic 模型](https://docs.pydantic.dev/latest/concepts/models/)、[嵌套错误位置](https://docs.pydantic.dev/latest/errors/errors/) 及 [JSON Schema](https://docs.pydantic.dev/latest/concepts/json_schema/)。CX 实现只依赖标准库和随附的 CX JSON 读写器，协议和可选转换规则由 CX 定义。
