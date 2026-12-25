# 原生生成文件与工程迁移

静态 CMake/Ninja 解释器现在把可表示的文件生成步骤写入目标的 `native.generators.actions`。这些步骤有明确的程序、argv、工作目录、输入、输出和动作依赖；原生构建在读取生成源文件之前执行所需动作。执行必须显式传入 `--allow-tools`。动作失败时构建保留已有输出和错误报告，并停止消费该批生成源文件。

`add_custom_command(OUTPUT ... COMMAND ... DEPENDS ... VERBATIM)` 支持多个顺序执行的 `COMMAND`、多个输出、`BYPRODUCTS`、项目内 `WORKING_DIRECTORY` 和 `DEPFILE` 描述。`add_custom_target` 可作为依赖组，带命令时以 `always = true` 保留其每次执行语义；`ALL` 目标进入默认编译目标的生成步骤。`add_dependencies` 把声明的生成目标接到消费目标。`configure_file` 继续在迁移导出阶段写入配置好的静态内容，不调用上游 CMake。

CMake 的虚拟二进制目录为 `cx-generated/<configuration>`。Debug 和 Release 导出分别保留 `generators-dev`、`generators-release` 以及配置对应的源文件集合。动作输入包含配置期产生的文本文件时，这些文件由迁移导出写入候选工程；单独的 `cx project generate cmake` 只规划动作，不写入这些静态文件。

Ninja 可将直接 argv 的源文件、头文件或资源生成边接入编译目标，保留显式、隐式、order-only 依赖及来源。规则内声明且内容已知的响应文件会展开为参数，外部或嵌套响应文件仍需显式规则。`depfile` 作为生成描述保留；当前动作每次执行，不声称已有依赖文件驱动的缓存或新鲜度复用。独立的外部 Ninja 构建树输出映射到候选工程内的 `cx-generated/ninja/<configuration>`。

原生路径以工作区根目录为基准。正则源选择会把对应配置中精确声明的未来输出纳入候选；它不会把其他缺失文件当成已有源文件。迁移导出复制声明的普通输入，跳过尚未产生的输出，并为生成包含目录保留候选路径。

下面是显式原生动作的形状：

```toml
[native.generators]
schema = "cx-generated-plan/1"

[[native.generators.actions]]
id = "app:generate-code"
program = "python3"
arguments = ["tools/generate.py", "schema.json", "generated/api.cpp"]
directory = "."
inputs = ["tools/generate.py", "schema.json"]
outputs = ["generated/api.cpp", "generated/api.hpp"]
depends-on = []
```

生成的 `.cpp` 仍需出现在消费目标的 `native.sources`，头文件目录仍需通过正常包含路径声明。迁移解释器会依据上游目标关系生成这些配置。它不会把每个生成源文件无条件加入所有目标。

当前保留的边界包括：项目内先编译再运行的代码生成工具、CMake `PRE_BUILD/PRE_LINK/POST_BUILD`、动态 shell 命令、Ninja `dyndep`、生成的二进制对象的 ABI 适配，以及纯生成器且没有编译目标的独立根。Ninja 清单自身的重新生成仍保留原有未表示约束；这些约束没有被当成普通文件生成动作自动批准。

新增测试入口为 `tests/generated_files.py --cx <cx可执行文件>`，固定材料位于 `tests/fixtures/generated_files/`。十个单元用例覆盖 CMake 动作顺序和配置隔离、目标配置与候选导出、Ninja 生成源和响应参数、错误源位置、工具许可、部分输出、依赖失败与循环。该批仅编写测试源码与材料，未执行测试、编译或上游构建。
