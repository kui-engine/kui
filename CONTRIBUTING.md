# Contributing

**English** · [简体中文](#参与贡献)

Thanks for your interest in Alloy KUI (KUI for short). Please read this first, so nobody spends time on something we cannot take.

## What this repository is

This repository is the SDK download hub and the C interface of Alloy KUI (KUI for short): the C headers, examples, documentation, the `find_package(KuiC)` config and the prebuilt runtime for three platforms.

The KUI engine source is not public, so the engine itself does not accept pull requests. This repository holds the SDK around it, released under the MIT license.

## Pull requests we accept

- `c/examples/`, `c/extensions/` — the C examples, and the sources of the `hello` extension and the `kui_media_audio` plugin
- `docs/` — the documentation (fixes to wrong or outdated text are welcome)
- `cmake/`, `tools/devtools_mcp/` — the `find_package(KuiC)` config and the DevTools MCP server

## Pull requests we do not accept

- `runtime/` — the prebuilt runtime libraries (binaries)
- `c/include/`, `c/abi/` — the frozen C ABI (`kui_c.h` and the export list): a change there is a change to the engine's interface, so it goes through an Issue
- `c/src/`, `c/tests/`, `c/CMakeLists.txt` — the C ABI layer and its tests, shown for reference only: building them needs the native C++ SDK, which is not public

For these, and for anything about the engine itself, open an Issue instead.

## Before you open a pull request

Please open an Issue first and describe what you want to change and why, so that we can say whether it fits before you spend time on it.

## License of contributions

Contributions are licensed under this repository's MIT license ([`LICENSE`](LICENSE)): what you submit comes in under the same terms the repository goes out under. By submitting a pull request you confirm that you have the right to license it this way (it is your own work, or you have permission to submit it). There is no contributor license agreement to sign.

## How accepted changes are applied

The content of this repository is generated from the SDK packages of each release. We bring an accepted change into the SDK sources and it ships with a following release, so a pull request's commits may not be kept as they are in this repository's history, and we do not promise when a change is merged or released.

## Support and bug reports

Use Issues. Discussions are not enabled. A useful bug report has:

- the version (the release tag or the package file name),
- your platform (operating system and architecture, plus the compiler, Go or Rust version you use),
- a minimal reproduction: the smallest code or page that shows the problem, and the exact steps.

Security problems do not go in public Issues: see [`SECURITY.md`](SECURITY.md).

---

# 参与贡献

[English](#contributing) · **简体中文**

感谢你关注 Alloy KUI（简称 KUI）。请先读完这一页，免得大家把时间花在我们无法接收的事情上。

## 本仓库是什么

本仓库是 Alloy KUI（简称 KUI）SDK 的下载中心，也放着 C 接口：C 头文件、示例、文档、`find_package(KuiC)` 配置，以及三个平台的预编译运行库。

KUI 引擎的源码不公开，所以引擎本身不接受 PR。本仓库放的是围绕它的 SDK，以 MIT 许可证发布。

## 接受 PR 的内容

- `c/examples/`、`c/extensions/`：C 示例，以及 `hello` 扩展与 `kui_media_audio` 音频插件的源码
- `docs/`：文档（欢迎修正错误或过时的说明）
- `cmake/`、`tools/devtools_mcp/`：`find_package(KuiC)` 配置与 DevTools MCP 服务器

## 不接受 PR 的内容

- `runtime/`：预编译的运行库（二进制）
- `c/include/`、`c/abi/`：冻结的 C ABI（`kui_c.h` 与导出清单）：它的改动就是引擎接口的改动，请先开 Issue 讨论
- `c/src/`、`c/tests/`、`c/CMakeLists.txt`：C ABI 层的实现与测试，仅供参考：构建它们需要不公开的原生 C++ SDK

这些内容，以及任何与引擎本身有关的事，请改开 Issue。

## 提 PR 之前

请先开一个 Issue，说明你想改什么、为什么改，这样我们可以在你投入时间之前告诉你是否合适。

## 贡献的许可

贡献按本仓库的 MIT 许可证（[`LICENSE`](LICENSE)）提交：你提交的内容，与本仓库对外发布时采用同一份条款（入站即出站）。提交 PR 即表示你确认自己有权这样授权（是你自己的作品，或已获准提交）。不需要签署任何贡献者许可协议。

## 被接受的修改如何落地

本仓库的内容由每个版本的 SDK 包生成。我们会把被接受的修改并入 SDK 的源码，随后续版本发布；因此 PR 的提交记录不一定原样保留在本仓库的历史里，我们也不承诺合并或发布的时间。

## 支持与问题反馈

请使用 Issues，未开启 Discussions。一份有用的问题报告包含：

- 版本（Release 标签或包文件名），
- 你的平台（操作系统与架构，以及你用的编译器、Go 或 Rust 版本），
- 最小复现：能说明问题的最小代码或页面，以及确切的步骤。

安全问题不要发在公开 Issue 里，见 [`SECURITY.md`](SECURITY.md)。
