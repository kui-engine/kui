# Security Policy

**English** · [简体中文](#安全策略)

This policy covers the SDK of Alloy KUI (KUI for short) that is published in this repository.

## Supported versions

Only the latest release is supported. Please reproduce a problem with the [latest release](https://github.com/kui-engine/kui/releases/latest) before you report it.

## Reporting a vulnerability

Please do not report security problems in public Issues, and do not post exploit details in public.

1. **Preferred:** use GitHub's private reporting. Open the **Security** tab of this repository and choose **Report a vulnerability** (direct link: <https://github.com/kui-engine/kui/security/advisories/new>). Only the maintainers can see the report.
2. **Otherwise:** send a message through the website's feedback page, <https://k-ui.cc/en/feedback/> (Chinese: <https://k-ui.cc/zh/feedback/>). Say that it is a security report, and keep exploit details out of the first message.

Please include the affected version (the release tag or the package file name), your platform, what you observed, and the smallest steps that reproduce it.

## Scope

In scope: what this repository ships — the runtime libraries in `runtime/`, the headers, and the bindings and examples.

The KUI engine source is not public and is not part of this repository, so reviewing the engine's source is out of scope here. Problems in how the shipped runtime behaves (for example a crash or a memory-safety bug that can be reached through the API or through a page it loads) are in scope; report them the same way.

The runtime also contains third-party libraries (see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)). If the flaw is in the upstream project, please report it upstream as well and tell us which version we ship.

## What to expect

We read reports as time allows. We do not promise a response time or a fix time frame. Please give us a reasonable chance to look at a report before you disclose it publicly.

---

# 安全策略

[English](#security-policy) · **简体中文**

本策略适用于本仓库发布的 Alloy KUI（简称 KUI）SDK。

## 支持的版本

只支持最新发布的版本。报告之前，请先在[最新 Release](https://github.com/kui-engine/kui/releases/latest)上复现。

## 如何报告漏洞

请不要在公开的 Issue 里报告安全问题，也不要公开贴出利用细节。

1. **优先：**用 GitHub 的私密报告。打开本仓库的 **Security** 页，点 **Report a vulnerability**（直达链接：<https://github.com/kui-engine/kui/security/advisories/new>）。只有维护者能看到这份报告。
2. **否则：**通过官网留言页提交：<https://k-ui.cc/zh/feedback/>（英文页：<https://k-ui.cc/en/feedback/>）。请写明这是安全问题报告，第一条留言里不要附利用细节。

请附上：受影响的版本（Release 标签或包文件名）、你的平台、你看到的现象，以及最小的复现步骤。

## 范围

属于范围：本仓库交付的内容——`runtime/` 里的运行库、头文件，以及绑定与示例。

KUI 引擎的源码不公开，也不在本仓库里，所以对引擎源码的审查不在本仓库的范围内。但随包运行库的行为问题（例如通过 API 或它加载的页面能触发的崩溃、内存安全问题）属于范围，照常按上面的方式报告。

运行库里还包含第三方库（见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)）。如果缺陷出在上游项目，请同时向上游报告，并告诉我们我们随包交付的是哪个版本。

## 你可以期待什么

我们会在时间允许时阅读报告，不承诺回复时间或修复时限。公开披露之前，也请给我们合理的时间查看。
