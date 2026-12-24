# CXFMT 块括号布局

在已有 CXFMT TOML 配置的 [style] 中可使用 brace-style = "preserve"、"attach" 或 "allman"。默认 preserve 保留既有块布局行为；attach 把识别的块开括号及 else/catch 附在上一行；allman 将其放到相同块深度的新行。适用于 C/C++ 和 Cpp2 的已识别 block，沿用 break-blocks、原有宏和注释保护，以及格式化范围处理。
