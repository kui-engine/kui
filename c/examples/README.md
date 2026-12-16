# KUI C ABI examples

这些示例全部是 C11 源码，并直接链接 `KuiC::C`：

| 示例 | 能力 |
|---|---|
| `quickstart/01_dom_basics/main.c` | Document、DOM、属性、内联样式、event、所有权（无窗口） |
| `quickstart/02_window/main.c` | Window、页面、click、timer、event loop（可自动退出） |
| `quickstart/03_lua_script/main.c` | Lua ScriptEngine 与 DOM bridge：脚本改页面、宿主读回（无窗口） |
| `quickstart/04_canvas_webgl/main.c` | 开窗，经 Lua bridge 取 Canvas2D / WebGL 上下文各画一笔，宿主再调脚本函数重画 |
| `quickstart/05_custom_element/main.c` | custom element 生命周期：connected 与 observed attributes 的 attributeChanged（无窗口） |
| `quickstart/06_platform_info/main.c` | OS 名与版本、显示器数、主显示器尺寸与缩放（无窗口） |
| `quickstart/07_http_client/main.c` | HTTP 客户端：设 User-Agent，给 URL 才同步 GET（默认不联网），响应所有权（无窗口） |
| `quickstart/08_media_lottie/main.c` | media 元素状态与音量、Lottie 设源播放（开窗；动画 `pulse.json` 在页面旁） |
| `quickstart/09_extension_3d/main.c` | extension loader：从目录加载扩展、确认 `<kui-3d-view>` 可用（无窗口） |
| `quickstart/10_pdf_export/main.c` | PDF 导出（A4、大纲、写系统临时目录；开窗，页面就是被导出的文档） |
| `quickstart/11_devtools/main.c` | Window DevTools server、页面、event loop（可自动退出） |

在 C SDK ZIP 的解压根目录构建全部示例：

```powershell
cmake -S examples -B build-c-examples -DKuiC_DIR="$PWD/cmake"
cmake --build build-c-examples --config Release
```

名单与数量以 `examples/quickstart.json` 为准（由示例对照清单生成，两处 CMake 都读它）；每个快速示例的
页面 `page.html` 与源码同目录（`quickstart/<NN_名>/`），构建后连同共享样式 `_shared/kui-example.css` 放到程序旁 `assets/` 下。
正式 C SDK ZIP 的解包门还会从包内源码重新编译全部快速示例；无窗口的会被实际执行。

完整迁移集位于发布包的 `examples/canonical/`：全部标准示例——按正式 Windows C++ SDK 的
example 产品逐一迁移，另加 API 巡览示例（数以 `scripts/derived_sdk_checks.py` 现读为准）——各有独立 `main.c`，全部直接链接 `KuiC::C`，并携带
自包含页面、Lua/Canvas/WebGL、media、Lottie 与 3D 素材。

**示例构成（按宿主逻辑）**：222 个手写 · 0 个运行器覆盖 · 0 个页面等价（共 222）。

手写：按 C++ 母版（或 API 巡览）逐个移植，窗口、按钮、动画、状态文字与扩展 / 媒体 / 网络调用等宿主逻辑由各语言按自己的写法实现，行为与 C++ 母版一致，每个都有 DevTools 真实点击用例验证；运行器覆盖：宿主逻辑只是加载页面或脚本，由示例运行器完整完成，同样有用例；页面等价：其余示例仍是「加载与母版相同的页面、入口为生成」，外观与页面脚本取自 C++ 母版，但还没有逐个手写的宿主逻辑，按 `docs/design_示例母版与多语言SDK示例同步.md` 的计划在后续版本改为手写。

可独立构建：

```powershell
cmake -S examples/canonical -B build-canonical-c-examples -DKuiC_DIR="$PWD/cmake"
cmake --build build-canonical-c-examples --config Release
```

C 示例包（`kui-c-examples-*`）的 `bin/kui_c_*.exe` 是这些目标由最终 C SDK staging 自举得到的
Release 产物，不依赖仓库构建目录。
