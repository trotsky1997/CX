# 声明生成文件动作

本轮交付源码与单元测试源码，未编译、未运行测试。

`cx project generate plan` 将显式 argv 动作转为 cx-generated-plan/1。`run` 规划并执行动作，`run-plan` 执行已声明计划；执行入口要求 `--allow-tools`。

```json
{"actions":[{"id":"model","program":"python","arguments":["tools/make_model.py","schema.idl","generated/model.cpp"],"directory":".","inputs":["schema.idl","tools/make_model.py"],"outputs":["generated/model.cpp"],"dependsOn":[],"environment":{}}]}
```

```text
cx project generate plan --root . --from generators.json --out generator-plan.json --json
cx project generate run-plan --root . --from generator-plan.json --allow-tools --json
```

输入、输出、depfile 和工作目录相对项目根。输出需要独立生产者；dependsOn 决定动作顺序，orderOnly 保留只影响顺序的输入角色。只有显式 always=true 的动作可不声明输出。runner 逐级创建工作目录和输出父目录，保留路径/reparse 边界；失败报告保留部分 stdout/stderr、实际生成及缺失输出，并停止后续动作。

CMake/Ninja 迁移使用相同 native.generators.actions 模型，并按配置隔离生成目录。可表示的静态程序与 argv 进入原生图，动态 shell 语义保留源位置错误。普通配置头继续通过已有 generate-header 路径处理。

CMake/Ninja 的生成动作计划转换也可使用 cx project generate cmake/ninja，显式命令描述由 --from 提供，--root/--entry/--profile 选择项目和配置。完整支持范围以迁移器实际能表示的语义为界。
