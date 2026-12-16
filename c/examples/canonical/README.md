# KUI 正式 Examples 的纯 C11 镜像

本目录提供逐项独立的 `main.c`：每个 canonical 示例一份，放在语言树 `<条目 id>/main.c`（条目 id = C++ 母版相对 `examples/` 的路径）。
范围是 Windows C++ SDK 实际交付集合（`examples/native` 目标加 `examples/apps/` 的顶层应用与 `html_loader`）再加 API 巡览示例（`kui_api_*`，
源在 `examples/api_tours/`）。数量写在 `examples/catalog.json`，只由 `scripts/derived_sdk_checks.py --canonical-example-count` 读一处，这里不写数字。所有
目标只链接 `KuiC::C`；公共窗口、资源与 Lua 宿主位于 `runtime/`，逐例的宿主逻辑（按钮、动画、状态文字与
network / media / extensions / 3D 调用）都在各自的语言树入口 `<条目 id>/main.c` 里，逐例 HTML/Lua 页面位于 `assets/<条目 id>/page.html`
（母版没有 `page.html` 的 `html_loader` 例外：它的页面是提交进仓库的静态文件 `examples/_shared/pages/kui_html_loader.html`，由同步工具 `scripts/sync_example_mirrors.py` 拷到 `assets/pages/`）。

**示例构成（按宿主逻辑）**：222 个手写 · 0 个运行器覆盖 · 0 个页面等价（共 222）。

手写：按 C++ 母版（或 API 巡览）逐个移植，窗口、按钮、动画、状态文字与扩展 / 媒体 / 网络调用等宿主逻辑由各语言按自己的写法实现，行为与 C++ 母版一致，每个都有 DevTools 真实点击用例验证；运行器覆盖：宿主逻辑只是加载页面或脚本，由示例运行器完整完成，同样有用例；页面等价：其余示例仍是「加载与母版相同的页面、入口为生成」，外观与页面脚本取自 C++ 母版，但还没有逐个手写的宿主逻辑，按 `docs/design_示例母版与多语言SDK示例同步.md` 的计划在后续版本改为手写。

仓库里有一个 `main.cpp` 不在正式产品集合里：`interop_example` 直接嵌入 Lua 库，这个依赖不是
`KuiC::C` 公共应用 ABI，不能在“只利用 C ABI SDK”的约束下诚实地逐行移植；它可公开的 Lua 能力
已由本集合的 5 个 Lua 及对应 C ABI 产品覆盖。旧仓内 3D 的五个示例（`engine_demo`、`kui_3d_demo`、
`gl_context_sharing`、`model_viewer`、`tank_game`）已在示例母版改造 S2 删除（Git 历史保留）；
3D 能力由本集合的 26 个 3D 示例（经 `kui_ext_3d` 扩展的纯 C ABI 路径）覆盖。

语言树里的手写入口：条目 id（母版相对 `examples/` 的路径）下有 `main.c` 的示例（例如 `native/animation/05_animation_delay/main.c`）直接编这份
手写源码，不再有 `generated/<目标>/`；它们的页面是母版 `page.html` 的拷贝，放在 `assets/<条目 id>/page.html`，页面引用的共享样式在 `assets/_shared/kui-example.css`。

`manifest.cmake` 与 `assets/` 下的页面、素材、共享样式是 `scripts/sync_example_mirrors.py`（只拷贝，示例母版改造 S5 第 35 轮取代了原来的生成器）
从对照清单、语言树与母版页面写出的，不得手改：

```powershell
python scripts/sync_example_mirrors.py --check
python scripts/sync_example_mirrors.py
```

独立构建（使用解压后的 C SDK 或仓内 `sdk/c` staging）：

```powershell
cmake -S examples/c -B build-canonical-c-examples -DKuiC_DIR=<sdk>/cmake
cmake --build build-canonical-c-examples --config Release --parallel 8
```

每个生成源都保留原目标名、权威 C++ 源路径和源文件 SHA-256 前缀。视觉页面与
内嵌 Lua 被复制到 C 版本；Canvas2D/WebGL 直接运行原始 Lua HTML 资源；Lua、
HTTP、media、extension 和 3D 目标由纯 C 宿主分别走对应 C ABI。复杂 C++
lambda 不会被伪装成 C++：公共交互通过 C 回调或页面内 Lua 实现。
