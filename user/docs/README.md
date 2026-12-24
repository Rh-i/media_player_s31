# 文档索引

本目录记录 USBPods S31 的目录结构、开发流程、回归测试、代码审查与待办。
仓库根目录的 [README.md](../../README.md) 是项目总入口。

| 文档 | 内容 |
|---|---|
| [layout.md](layout.md) | 目录结构、构建方式、双核任务布局、内存与同步模型 |
| [development.md](development.md) | 开发环境、串口权限、配置锁定、clangd、WebUI/TUI 使用与排错 |
| [testing/headsets.md](testing/headsets.md) | 三副耳机的回归矩阵、历史实测结果与当前需要复测的项目 |
| [roadmap.md](roadmap.md) | 当前状态、待办与下一步验证计划 |
| [review.md](review.md) | 全工程代码审查结论、已修复问题和剩余修改建议 |
| [product-plan.md](product-plan.md) | 三源两输出需求、路由规则与最终双板硬件规划摘要 |
| [companion-board-plan.md](companion-board-plan.md) | 最终双板硬件方案定稿（2×36P BTB、上下板、电源、QSPI/LVGL、检查清单） |
| [screen-subsystem-schematic.md](screen-subsystem-schematic.md) | 屏幕/触摸/BV6820A/ES8389/TCA9555 网络表与 BOM 初稿 |
| [pinout.xlsx](pinout.xlsx) | 最终双板引脚分配表（唯一准绳：BTB/上下板/GPIO/模组64P/复用复位/接口） |
| [porting-status.md](porting-status.md) | 移植进度、开发板测试记录与最终硬件方案 |
| [porting-notes.md](porting-notes.md) | 移植基线、开发板验证记录与最终硬件方案提示 |

维护约定：

- 涉及硬件实测的结论必须写明固件版本/日期；代码修复后未上板验证的项目要标为“待复测”。
- 临时本机路径、个人串口和生成产物不要写进文档，统一放到 `user/tools/env/` 或被 `.gitignore` 忽略的文件。
