import { chip } from "./chip.mjs"
import { icon } from "./media.mjs"

const cx = [
  ["Run a file","运行文件","A program in a single file","运行一个文件里的程序","Save a C++23 source file as hello.cpp. CX selects the compiler, builds it and runs it.","将 C++23 源文件保存为 hello.cpp。CX 会选择编译器、构建并运行程序。","hello.cpp","cpp",
    '#include <print>\n\nint main() {\n    std::println("Hello, CX!");\n}',"cx run hello.cpp","index"],
  ["Add a library","添加依赖","Use the repository you have","直接使用已有仓库","A Git tag selects a release. The lockfile records the commit that the tag resolved to.","用标签选择版本，锁文件记录该标签实际指向的提交。","cx.toml","toml",
    '[package]\nname = "consumer"\n\n[dependencies]\nlibabc = { git = "../libabc", ref = "v0.1.0" }',"cx fetch && cx tree --locked --offline --json","git"],
  ["Check a project","检查项目","Read the result in CI","在 CI 中读取结果","Discover the available commands and read diagnostics separately from build logs.","查询可用命令，在自动化流程里单独处理结构化诊断和构建日志。","checks.sh","bash",
    'cx --help --json\ncx fmt --check\ncx check --json\ncx lint --json\ncx test --json',"cx build --release --json","automation"]
]
const cxc = [
  ["Compile","编译程序","Compile a C++23 program","编译 C++23 程序","Use the hosted compiler with its matching C++ library. On Windows choose an .exe output.","使用宿主编译器和配套的标准库。在 Windows 上将输出文件名改为 .exe 结尾。","answer.cpp","cpp",
    '#include <print>\n\nint main() {\n    std::println("{}", 6 * 7);\n}',"cxc -std=c++23 answer.cpp -o answer","index"],
  ["Inspect IR","查看 IR","Read the intermediate code","阅读中间表示","Compile a small function through the native cppgm frontend. The result is a text file you can inspect.","用 cppgm 原生前端编译一个小函数，得到可读的文本文件。","twice.cpp","cpp",
    'int twice(int n) { return 2 * n; }\n\nint main() {\n    return twice(21) - 42;\n}',"cxc --backend=native --emit-lowir twice.cpp -o twice.ir","driver"],
  ["Experiment","语言实验","Try pattern matching","试用模式匹配","Enable one experiment from the C++29 working profile. This syntax may change as the proposal evolves.","单独启用 C++29 工作配置中的一项实验。提案演进时，实验语法可能变化。","match.cpp","cpp",
    'constexpr int answer(int n) {\n    return match (n) {\n        case 0 => 42; case _ => 1;\n    };\n}\nstatic_assert(answer(0) == 42);',"cxc -std=c++29 --experimental=pattern-matching -c match.cpp","experiments"]
]

export function home({name,zh,T,guide,url,code,desc,repo}) {
  const isCX=name==="CX", data=isCX?cx:cxc
  const title=isCX?T("The C++<br>Experience","从源码到<br>可执行程序"):T("The C++<br>Compiler","看清编译的<br>每一步")
  const cards = isCX ? [
    ["01","Registries","上游注册表","Query vcpkg, BCR, Xmake, Conan, Homebrew, conda-forge and Windows catalogs through one package record. Lock supported source dependencies for offline builds.","统一查询 vcpkg、BCR、Xmake、Conan、Homebrew、conda-forge 及 Windows 包目录。区分源码、二进制和元数据，锁定支持的源码依赖供离线构建。","registries"],
    ["02","Checks","质量检查","Check formatting, compile, lint and run executable tests with separate commands and exit codes.","独立执行格式检查、编译、静态分析和可执行测试，分别查看退出状态。","checks"],
    ["03","Build graph","构建图","Inspect package settings, plan a workspace and trace a dependency back to the file that changed.","查看有效包配置，预览工作区计划，追踪引起重编译的文件。","project"]
  ] : [
    ["01","Language profiles","语言配置","Compile C++23 by default. Opt into C++26 or test the C++29 working profile with feature probes.","默认使用 C++23。按需切换到 C++26，或用功能探测检查 C++29 工作配置。","experiments"],
    ["02","Modules","模块","Build a named interface, import it in another translation unit and link both objects.","先构建命名模块，再从另一个翻译单元导入它并链接目标文件。","modules"],
    ["03","Runtime","运行库","Inspect the link plan for static, shared and freestanding programs.","查看静态运行库、动态运行库与独立环境的实际链接计划。","runtime"]
  ]
  const primary=guide("index")
  const label=isCX?T("C++ toolchain","C++ 开发工具链"):T("A fork of cppgm","源自 cppgm")
  const words=T("Get started","快速开始")
  return `<section class="hero wrap">
    <div class="hero-text">
      <p class="tag"><span></span>${name}<i>/</i>${label}</p>
      <h1>${title}<em>.</em></h1>
      <p class="lede">${desc}</p>
      <div class="actions">
        <a class="cta" href="${primary}">${words}${icon("arrow")}</a>
        <a class="secondary" href="${repo}">${icon("github")}${T("View source","查看源码")}</a>
      </div>
    </div>
    <figure class="board">${chip(name,T("An exploded view of three circuit boards bearing the "+name+" mark","三片分层电路板，顶层印有 "+name+" 标识"))}
    <figcaption><span>01 / ${name}</span><span>${isCX?"CLI &nbsp;·&nbsp; GRAPH &nbsp;·&nbsp; CXC":"DRIVER &nbsp;·&nbsp; IR &nbsp;·&nbsp; NATIVE"}</span></figcaption></figure>
   </section>
   <section class="examples" id="examples"><div class="wrap">
    <div class="example-head"><h2>${T("At the terminal","命令行示例")}</h2>
    <div class="switch" role="tablist" aria-label="${T('Example','示例')}">${data.map((s,i)=>`<button role="tab" id="tab-${i}" aria-controls="example-${i}" aria-selected="${i===0}" tabindex="${i?'-1':'0'}">${s[+zh]}</button>`).join("")}</div></div>
    ${data.map((s,i)=>`<div class="example" role="tabpanel" id="example-${i}" aria-labelledby="tab-${i}" ${i?"hidden":""}>
      <div class="caption"><h3>${s[2+Number(zh)]}</h3><p>${s[4+Number(zh)]}</p>
        <a class="under" href="${guide(s[10])}">${T("Open guide","阅读指南")} ${icon("arrow")}</a></div>
      <div class="sample">${code(s[8],s[7],s[6])}${code(s[9],"bash","",true)}</div>
    </div>`).join("")}
   </div></section>
   <section class="wrap topics"><h2>${T("Explore ","深入了解 ")}${name}</h2>
    <div class="sections">${cards.map(c=>`<a href="${guide(c[5])}"><span>${c[0]} ${icon("arrow")}</span><h3>${c[1+Number(zh)]}</h3><p>${c[3+Number(zh)]}</p></a>`).join("")}</div>
   </section>
   <section class="wrap boot"><a href="${guide("bootstrap")}">
    <div><h2>${T("Rebuild "+name+" with itself","用 "+name+" 重建 "+name)}</h2>
      <p>${T("Compare two clean generations and inspect their digests.","隔离两代构建的缓存，核对每一代的产物摘要。")}</p></div>
      <b>${T("Self-hosting","自举指南")} ${icon("arrow")}</b></a></section>`
}
