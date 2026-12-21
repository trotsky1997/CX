# cx.model for C++

`cx-model` 0.1.0 maps JSON to C++ values. One declaration drives validation, serialization and JSON Schema. Callers receive the requested type or a collection of errors with string keys and integer indices. The application needs neither Python nor a network connection.

## Start with a C++23 application

```sh
cx new account
cd account
cx add cx-model --offline --json
```

Replace `src/main.cpp` with the following and run `cx run --locked --offline`. For a type that cannot be edited, define a free `constexpr auto cx_fields(std::type_identity<Account>)` in the namespace of `Account`.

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

The first record prints `Ada 4`. The second record reports both the missing `handle` and an out-of-range `level`.

## Use the portable ZIP

The archive includes the matching `cx/json.hpp`. With a C++23 compiler and a standard library that provides `std::expected`, run the following from the extracted `cx-model-0.1.0` directory.

```sh
c++ -std=c++23 -Iinclude example.cpp -o example
./example
c++ -std=c++23 -Iinclude test.cpp -o test
./test
```

The header API uses `#include <cx/model.hpp>`. Choose a single entry point per translation unit. The CXC Strict checks require a toolchain with those checks enabled.

## Derive the fields from an aggregate

Enable reflection in the consuming project. CX rebuilds the imported source module using the selected language mode, and records the effective mode in the lock. `cx-model` opts in to C++23, 26 and 29. For an existing project run `cx lock --offline` after editing the manifest, then `cx run --locked --offline`.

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

This example emits the canonical JSON, four field errors and the model schema. Reflection covers public, named, addressable members of aggregates without base classes. Bit-fields and read-only fields cannot be bound. An explicit field list takes precedence, and only members on that list participate.

| Purpose | C++23 descriptors | CXC reflection |
| --- | --- | --- |
| Wire key | `.alias("displayName")` | `[[=cx::model::alias("displayName")]]` |
| Inclusive limits | `.range(1, 10)`, `.ge(1)`, `.le(10)` | `[[=cx::model::bounds{1, 10}]]` |
| Length or collection size | `.length(2, 20)` | `[[=cx::model::length{2, 20}]]` |
| Accept missing key | `.defaulted()` | `[[=cx::model::defaulted]]` |
| Keep scalar type strict | `.strict()` | `[[=cx::model::strict]]` |
| Schema description | `.describe("Total seats")` | Use a descriptor |

- `std::optional<T>` accepts `null`. Presence and nullability are independent. Missing keys need `defaulted`. The value comes from `T{}` and is validated on omission. Constructors must initialize every member that will be read.
- Supported fields include booleans, up to 64-bit integers, finite `float` and `double`, UTF-8 strings, nested records, vectors, fixed arrays, string-keyed `std::map` and a single optional layer. Lengths count Unicode code points. Floating-point fields allow rounding within the destination format and reject overflow or underflow to zero.
- Strict integer input excludes booleans, strings, decimals and exponents. Unknown and duplicate keys fail by default. With `options{.types = typing::coerce, .extra_fields = extra::ignore}`, short numeric strings following JSON grammar and lowercase `"true"` or `"false"` can be converted, and unrecognized fields are ignored. Use `strict` on a scalar field to retain its type check.
- A static or argument-dependent `cx_validate` runs once a record's fields pass. Use stable, nonempty codes and wire keys. Custom callbacks are responsible for their own messages and exceptions.

## Handle validation errors

`validate_json<T>` and `validate<T>` accept JSON text or a CX JSON value. `dump_json` and `dump` revalidate modified objects. Each returns `std::expected`. Check it before accessing the value.

```json
{"format":"cx.model.errors/1","errors":[{"loc":["members",0,"age"],"type":"int_type","msg":"Expected an integer without a decimal point or exponent"}],"truncated":false}
```

A location runs from the root to the field. Strings are keys and integers are zero-based indices. A syntax error can also report a byte `offset`. Use `type`, `loc` and `truncated` for automation. Built-in messages omit offending values. Paths may contain input keys and custom messages are application-defined. Redact these as appropriate.

Default limits are 8 MiB each for input and serialized output, 100000 items per collection, path depth 64 and 64 collected errors. At least one error is retained. The model depth ceiling is 128. The JSON reader enforces its own limits. Collection sizes are checked after parsing a tree. Output size is checked after serialization. These options do not bound total process memory.

## Export JSON Schema

`schema<T>()` produces a JSON value. `schema_json<T>()` produces text. Recursive records and later occurrences of the same record use `$ref` in a Draft 2020-12 document. Duplicate aliases and inconsistent constraints are compile-time errors. Schema generation throws `std::domain_error` for invalid declared defaults. The schema describes the canonical wire form. Use the C++ validator for lexical restrictions, floating-point precision, limits and application predicates. `x-cx-validator` signals an additional predicate.

Design references include [reflect-cpp](https://github.com/munich-data-engineering/reflect-cpp), [Pydantic models](https://docs.pydantic.dev/latest/concepts/models/), [error locations](https://docs.pydantic.dev/latest/errors/errors/) and [JSON Schema](https://docs.pydantic.dev/latest/concepts/json_schema/). CX defines its own conversion rules and wire errors. The implementation uses the C++ standard library and the included CX JSON reader.
