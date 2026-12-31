# S40blood B6 · Cap’n Proto CLI 位置映射

`src/capnp_command.cpp` 的 JSON 输出沿用 `offset`、`line`、`column` 三个键。原有 `capnp_cli_schema_projection::location` 现在调用 [类型映射](../src/capnp_cli_location.hpp)。CLI 的声明、注解、方法、参数等位置来自两个独立类型 `schema::Location` 与 `interface_model::Location`。

每个模板实例在编译期生成一张只读表。每项以公开的 `std::size_t Location::*` 绑定真实成员，记录成员名、JSON 键与偏移。类型不匹配、找不到成员和访问受限由 C++ 语义直接诊断。静态断言拒绝遗漏的映射项、重复成员、重复键、空键和内嵌 NUL。结构化绑定要求恰好三个实例字段，新增成员必须同时更新投影合同。当前范围只包括这两个位置类型，未提供通用结构体反射。

## 生成和复现

在 Linux x86-64 的普通 Native SDK 环境中，从 CX 根目录运行以下命令。输出目录必须是新的。交叉执行时可加 `--runner /absolute/runner`，执行器需在同一绝对路径提供源码、SDK、指定的 libc 和可写的输出目录。

```sh
python3 tools/s40blood_capnp_mapping.py --compiler "$CXC" --libc "$LIBC" --directory "$WORK/maps"
python3 tests/s40blood_capnp_mapping_cli.py --compiler "$CXC" --libc "$LIBC" --directory "$WORK/check"
python3 tests/s40blood_capnp_mapping_cli.py --compiler "$CXC" --libc "$LIBC" --directory "$WORK/replay" --case inaccessible
```

[生成器](../tools/capnp_cli_mapping.cpp) 每次编译选择一个真实类型，读取同一张表和 CLI 投影。工具用实际编译器的输入摘要与包含路径探测结果复核输入。只有两个实例都编译、链接和执行成功且输入仍然有效，才发布 `current.maps.json`。该记录包含生成器版本、头和生成器的内容摘要、每个映射的输出摘要、成员类型和布局、字段数、读取文件数与搜索记录数。原始动作、诊断、依赖和链接记录保存在同一目录。执行器的 CPU 与内存统计属于观察进程的子进程，不能当作容器内被测程序的独立资源测量。

[定向测试](../tests/s40blood_capnp_mapping_cli.py) 编译真实命令，并从源代码构建原有投影测试和模型实现。其余编辑只应用于私有副本。重排 schema 的字段只改变 schema 映射，更改共享 JSON 键会改变两张表，更改同一头内无关的解析上限需要重查输入但两张表内容均保持不变。测试还在原本未命中的搜索位置加入同名头，检查旧输入记录失效。额外用例修改依赖记录的字节并检查摘要拒绝，再让第一个实例成功、第二个实例因访问受限失败，确认整对映射均未发布。每个拒绝样例核对实际诊断文件、行、列与输出缺失，`summary.json` 中的 case 名称可直接传给 `--case`。

这些比较按实际生成的数据判定映射变化。这里始终执行干净对照，不推断 B1 已覆盖成员身份，也不据此跳过生产编译或宣称缓存加速。
