> **本目录 / This folder** — C 包（`kui-c-sdk-3.62.1-<平台>.zip`，[Release](https://github.com/kui-engine/kui/releases/tag/v3.62.1)）里除运行库以外的部分；运行库在仓库根的 `runtime/<平台>/`，`find_package(KuiC)` 配置在仓库根的 `cmake/`。下文是包内 README 原文，其中「包根目录」的 `bin/`、`lib/` 对应 `runtime/<平台>/`，`cmake/` 对应仓库根的 `cmake/`；从本仓库编译示例见[根目录 README](../README.md)。
> Everything of the C package (`kui-c-sdk-3.62.1-<platform>.zip`, [Release](https://github.com/kui-engine/kui/releases/tag/v3.62.1)) except the runtime, which is in `runtime/<platform>/` at the repository root (the `find_package(KuiC)` config is in the top-level `cmake/`). The text below is the package README; its package-root `bin/` and `lib/` are `runtime/<platform>/` and its `cmake/` is the top-level `cmake/`. See the [top-level README](../README.md) for building from this repository.

# KUI C SDK

用 C 调用 KUI：界面写在 HTML 和 CSS 里，程序通过 `kui_c.h` 这一个头文件创建窗口、加载页面、读写 DOM、响应事件。
Go、Rust 和 C++ Wrapper 调用的也是这同一套接口，所以它也是给其他语言做绑定的起点。

> **平台**：Windows x64（功能最全）、Linux x64、macOS arm64。C 接口的版本号与 KUI 产品版本一致，3.x 内只增不改。

> **用 C++ 开发，请下载 C++ Wrapper 包。** `kui-cpp-wrapper-sdk-<版本>-<平台>.zip` 在这套 C 接口上提供 `<kui/kui.h>`
> 和 `KuiC::Cpp`，带全部原生 C++ 示例与 C++ API 巡览示例的源码，运行库与本包逐字节相同，见
> [../cpp_wrapper/README.md](https://github.com/kui-engine/kui-cpp#readme)。本包（`kui-c-sdk`）只有纯 C：`find_package(KuiC)` 提供 `KuiC::C`、
> `KuiC::ExtensionAPI`、`KuiC::MediaAPI`，没有 `KuiC::Cpp`。

## 包里有什么

`kui_c`（Windows 上是 `kui_c.dll`）用纯 C 接口提供 KUI 的应用开发功能，公共头文件里没有 STL、异常或 C++ 虚表。
从 C 能用到：平台与窗口、DOM、事件、CSS 与几何、DevTools、网络、Lua 脚本、自定义元素、动态扩展、音视频、Lottie、
页面脚本里的 Canvas 2D 与 WebGL（3.62.0 起 Canvas 2D 也能直接从 C 画，见下文）、PDF，以及独立 3D 扩展 `kui_ext_3d` 的调用协议。

| 位置 | 内容 |
|---|---|
| `include/kui_c.h` | 全部 C 接口；写扩展和媒体插件用的协议头在 `include/kui/extension/`、`include/kui/media/` |
| `bin/`、`lib/` | 运行库：`kui_c`、`kui`、扩展与媒体插件、FFmpeg（Windows 的导入库 `kui_c.lib` 在 `lib/`；Linux / macOS 的布局见下文） |
| `cmake/` | `find_package(KuiC)` 的配置 |
| `examples/` | 全部快速示例的 C11 源码与页面 |
| `examples/canonical/` | 全部标准示例的 C11 源码、页面和素材：与 C++ 原版示例一一对应，另加 API 巡览示例 |
| `extensions/hello/`、`extensions/kui_media_audio/` | 最小扩展与纯 C11 音频插件的源码（包里的 `kui_media_audio` 运行库就是用这份源码编出来的） |
| `src/`、`tests/`、`CMakeLists.txt` | C 接口这一层的实现与测试，见下文「C 接口层的源码」 |
| `abi/` | 导出函数清单 `kui_c_3.exports` 与兼容规则 |
| `docs/`、`tools/devtools_mcp/` | 与语言无关的文档（14 份，索引在 `docs/README.md`）；调试运行中 KUI 程序的 DevTools MCP 服务（用法见其 README） |
| 包根 | `THIRD_PARTY_NOTICES.md`（第三方许可声明，末尾是补充说明）与 `licenses/`（它引用的第三方许可证原文）、`BUILD_INFO.txt`、覆盖全部文件的 `SHA256SUMS.txt`、解压后自检用的 `verify_package.py` |

本包只带 Release 运行库，不带调试符号，也不含 KUI 引擎核心的源码。C++ 专属的入门、教程与组件 / 扩展编写指南不在本包里。

## 先跑一个示例

在解压后的包根目录构建全部示例：

```powershell
cmake -S examples -B build-c-examples -DKuiC_DIR=$PWD/cmake
cmake --build build-c-examples --config Release

cmake -S examples/canonical -B build-canonical-c-examples -DKuiC_DIR=$PWD/cmake
cmake --build build-canonical-c-examples --config Release
```

快速示例的程序名是 `kui_c_example_<名字>`，标准示例是 `kui_c_<名字>`（如 `kui_c_native_3d_engine_01_hello_triangle`）；
构建时运行库和页面会复制到程序旁边。最小的开窗程序是快速示例 `kui_c_example_02_window`。

不想编译，就下载预编译示例包 `kui-c-examples-<版本>-<平台>.zip`（在同一个 GitHub Release 里），解压后直接运行
`bin/kui_c_example_*.exe`、`bin/kui_c_*.exe`。示例包里是全部快速示例、全部标准示例和扩展示例要用的 `kui_ext_hello`，
运行库与本包逐字节相同，`assets/` 放在程序旁边，`PREBUILT_ARTIFACTS.json` 列出了全部文件。
本包里的源码可以编出同样的程序。

加载 `kui_ext_hello` 的扩展示例要它在程序旁边：示例包里已经带着；自己编示例时，用 `extensions/hello/` 编出来放过去
（本包的 `bin/` 不带这个示例扩展）。

## 在自己的工程里用

```cmake
find_package(KuiC 3 CONFIG REQUIRED)

add_executable(c_app main.c)
target_link_libraries(c_app PRIVATE KuiC::C)
kui_c_copy_runtime_dlls(c_app)
```

`kui_c_copy_runtime_dlls()` 在构建后按配置复制 `kui_c.dll` 和匹配的 `kui.dll`，以及包里的扩展、媒体、3D、PDF、FFmpeg
运行库和 3D 材质文件。Linux / macOS 上 `libkui_c` 与 `libkui` 经 RPATH 找到、不复制，只把 `bin/` 里按目录加载的扩展 / 媒体插件
放到程序旁边。

`KuiCConfig.cmake` 与 Wrapper 包里的是同一份：`KuiC::Cpp` 只在带 `cpp_wrapper/` 的 Wrapper 包里定义
（`KuiC_CPP_WRAPPER_FOUND` 为 `TRUE`），在本包里链接它，配置时会报「找不到目标」。

Debug 构建也链接、部署 `bin/` 里同一份 Release 版 `kui_c.dll` / `kui.dll`：C 接口不传 CRT 对象，`/MD`、`/MDd`、`/MTd`
的工程都实际运行过。`KuiC_USE_DEBUG_VARIANT` 只在包里另有 `bin/debug` 时起作用，本包里开或关结果相同，
`KuiC_DEBUG_VARIANT_SELECTED` 为 `FALSE`。

### 最小示例

```c
#include <kui_c.h>

int main(void) {
    KuiDocument* document = NULL;
    KuiScriptEngine* engine = NULL;
    int success = 0;
    char error[256];
    size_t error_len = 0;

    if (kui_document_create(&document) != KUI_OK) return 1;
    kui_document_load_html(document, "<h1>Hello from C</h1>", 0);
    if (kui_script_engine_create(&engine) != KUI_OK) return 2;
    kui_script_engine_bind_document(engine, document);
    kui_script_engine_eval(engine, "value = 6 * 7", 0, "main", 0,
                           &success, error, sizeof error, &error_len);
    kui_script_engine_release(engine);
    kui_document_release(document);
    return success ? 0 : 3;
}
```

### 调用约定

- 所有对象都以不透明句柄传递。
- 输入字符串一律是 UTF-8 `(pointer, length)`；长度为 0 时按 NUL 结尾读取。
- 输出字符串用两次调用：先取长度，再由调用方分配缓冲区读取，内存由调用方分配和释放。
- 所有失败都通过 `KuiStatus` 返回，异常不会越过 C 接口。
- 返回的 Document、Element、HTTP response 等持有引用，用完调用对应的 `kui_*_release()`；回调参数里的 `KuiEvent*`
  与元素句柄只是借用。
- `kui_http_client_fetch_async` 的 response 句柄由回调接管并释放；它的回调在 HTTP 工作线程上执行。
  要在回调里操作 DOM，改用回调在主线程执行的 `kui_http_client_fetch_async_on_main_thread`。
- 线程：除 `kui_platform_post_to_main_thread` 外，所有函数只能在主线程（调用
  `kui_platform_init` 的线程）调用；其他线程的结果用它交回主线程。平台关闭时还在排队
  的任务不执行，改调可选的 `discard_fn` 释放状态。

### 写自己的扩展和媒体插件

纯 C 扩展链接单独的协议目标：

```cmake
find_package(KuiC 3 CONFIG REQUIRED)
add_library(my_extension SHARED my_extension.c)
target_link_libraries(my_extension PRIVATE KuiC::ExtensionAPI)
```

包里 `extensions/hello/` 是可以单独重建的完整例子；`extensions/kui_media_audio/` 是纯 C11 的音频插件源码，带 miniaudio
单头文件与许可，`cmake -S extensions/kui_media_audio -B build-audio -DKuiC_DIR=<包>/cmake` 可以直接重建。
写媒体插件用 `KuiC::MediaAPI`，参考 `extensions/kui_media_audio/`。

包里自带的扩展，C 程序和 Wrapper 程序（Wrapper 包带同一份运行库）都能直接用：`Document::initExtensions()` /
`ExtensionManager::invoke()` 覆盖编辑器、PDF 与 3D，`Element` 的媒体方法覆盖音频和视频，`kui_c_copy_runtime_dlls()`
会部署对应的运行库和材质文件。编辑器、PDF、视频、3D 这几个扩展与媒体插件只以预编译运行库随包交付，实现源码不随包；
音频插件的源码随包。

3D 宿主入口虽然是纯 C 接口，但 `kui_ext_3d` 本身链接原生 C++ 引擎（`Kui::Kui`）并使用引擎、Filament 与 Bullet 的类型，
所以不能用本包构建它；它的预编译运行库随包提供，要改扩展本身需要原生 C++ SDK。

## Canvas 2D（第 20 节，3.62.0 起）

`kui_canvas2d_get(element, &ctx)` 取 `<canvas>` 的 2D 上下文（同一画布每次返回同一个上下文，拥有一个引用，用 `kui_canvas2d_release` 释放；
上下文握着画布，元素句柄先放掉也能继续画），之后的 `kui_canvas2d_*` 与浏览器 / Lua 的 `CanvasRenderingContext2D` 同语义、同一份实现：
状态栈、变换、矩形、路径（`kui_canvas2d_append_path` 与 `kui_canvas_path_append` 一次提交整段 verb 与点数组，调用开销大的语言绑定用它）、渐变、
文本与 `measure_text`、图像（`kui_canvas_image_*`，来源是 RGBA8 / BGRA8 像素或本地文件）、`get_image_data` / `put_image_data` 与整张画布的
`kui_canvas_read_pixels`。约定：颜色是 `0xRRGGBBAA` 或 CSS 串两种入口；像素缓冲默认 RGBA8 非预乘（`KUI_CANVAS_PIXEL_BGRA8_PREMUL` 是预乘 BGRA）；
按规范会被静默忽略的参数（NaN、负半径、越界枚举）在这里返回 `KUI_ERR_INVALID_ARG`，字体 / 颜色 / SVG 路径串写坏返回 `KUI_ERR_PARSE`；
带 `struct_size` 的结构（`KuiCanvasTextMetrics`、`KuiCanvas2DState`）第一个字段必须填。只能在主线程调用（debug 构建会断言）。已知缺口见 `kui_c.h` 第 20 节注释。

第 20 节后来追加的部分（在节末）：图案（`kui_canvas_pattern_*`，`KuiCanvasRepetition`，`set_fill_pattern` / `set_stroke_pattern`）、滤镜 `set_filter_css`、
命中测试（`is_point_in_path` / `is_point_in_stroke`，当前路径与路径对象各一对，填充规则显式给出）、路径对象 `kui_canvas_path_clone` / `kui_canvas_path_add_path`、
编码图像 `kui_canvas_image_create_encoded`（与 `<img>` 同一个解码器，不需要窗口）、元素图源 `kui_canvas_image_from_element` / `kui_canvas2d_draw_element`、
离屏画布 `kui_canvas_offscreen_create`（返回 `KuiCanvas2D*`，所有 `kui_canvas2d_*` 都能用；句柄是唯一引用，`kui_canvas2d_release` 销毁它）/ `kui_canvas_offscreen_to_image`、
状态读回 `kui_canvas2d_get_state` / `get_state_string` / `get_line_dash`。`<img>` 还没有图是 `KUI_ERR_NOT_FOUND`，编码字节解不出来是 `KUI_ERR_PARSE`；
`set_filter_css` 这一版照收任何串、不返回 `KUI_ERR_PARSE`。

完整示例：`examples/api_tours/canvas2d`（C / Go / Rust / C++ 同一套页面与检查）；测试：`tests/test_kui_c_canvas.c`
（含两幅「同一组绘制命令经 Lua 与经 C 画出的像素逐字节相等」的对照，第二幅覆盖图案、滤镜、元素图源、离屏画布与路径复制）。

## 原生 GL 画布（第 21 节，3.62.0 起，Windows 与 Linux（X11）+ 真 GPU 渲染器）

宿主用自己的 OpenGL 直接画进 `<canvas>`：`kui_glcanvas_get(element, &options, &gl)` 取画布的 GL 上下文（`KuiGLCanvasOptions` 填 `struct_size`，可要深度 / 模板、`auto_size`、`msaa_samples`），在 `kui_glcanvas_set_draw_callback` 的回调里（`kui_glcanvas_request_frame` 只出一帧，`kui_glcanvas_set_continuous` 每帧一次，窗口不进空闲）或回调之外的 `kui_glcanvas_begin` / `kui_glcanvas_end` 之间发 GL 命令；回调里 GL 上下文已当前、画布帧缓冲已绑好、状态是文档化的默认值，回调结束 KUI 复位。

GL 函数经 `kui_glcanvas_get_proc_address` 取，宿主不需要链接 GL 库（Linux 上它走 `glXGetProcAddress`，对任何名字都可能给出非空地址，可选函数先按 GL 版本 / 扩展串判断）；`kui_glcanvas_get_info` 报版本 / 渲染器 / 最大纹理 / 实际采样数。位图尺寸与读像素复用第 20 节的 `kui_canvas_set_backing_size` / `kui_canvas_get_backing_size` / `kui_canvas_read_pixels`；改尺寸发 `KUI_GLCANVAS_EVENT_RESIZED`（旧内容丢弃，要重画），渲染器 / 窗口换掉时发 `LOST` 与 `RESTORED`（`context_generation` 加一，GL 对象要重建）。

macOS、CPU 光栅渲染器（含 `KUI_FORCE_CPU=1`）与软件 OpenGL（GDI Generic、Mesa llvmpipe 等，远程桌面 / 没有 GPU 的虚拟机常见）上 `kui_glcanvas_is_supported` 为 0、`kui_glcanvas_get` 返回 `KUI_ERR_NOT_SUPPORTED`，画布类型不被锁定（三个平台导出同一组函数）；环境变量 `KUI_GL_CANVAS_ALLOW_SOFTWARE_GL=1` 放行软件 OpenGL，只用于测试与诊断（如 Linux CI 的 Xvfb），三个平台语义相同，不要随产品打开。画布占的显存与内存随位图尺寸增长，`msaa_samples` 大于 1 时多一个同尺寸的多重采样颜色缓冲，要深度 / 模板时再多一个缓冲；位图取实际需要的物理像素，要跟随布局就用 `auto_size`。完整示例：`examples/api_tours/canvas_gl`（C / Go / Rust / C++ 同一套页面与检查）；测试：`tests/test_kui_c_canvas.c`（GL 段）。

## Linux / macOS 包

`kui-c-sdk-<版本>-linux-x64.zip` / `kui-c-sdk-<版本>-macos-arm64.zip` 与 Windows 包同一份内容（对应的示例包
`kui-c-examples-<版本>-linux-x64.zip` / `-macos-arm64.zip`），差异只在平台约定：

- `lib/` 放链接用的 `libkui_c.so|.dylib` 与 `libkui.so|.dylib`（同时也是运行库）；`bin/` 放按目录加载的扩展 / 媒体
  插件（示例按可执行文件所在目录找扩展；示例包的 `bin/` 再加上程序与 `assets/`，`lib/` 相同）。
- 只有 Release：Windows 上分 Debug 变体是为了 MSVC 的 Debug CRT，Linux / macOS 没有这个问题；`KuiC_USE_DEBUG_VARIANT`
  在这两个平台上不起作用。
- 不带构建机路径：`libkui_c` 的 RPATH 只有 `$ORIGIN`（`@loader_path`），示例包里的预编译程序是 `$ORIGIN/../lib`。自己构建的
  程序由 CMake 默认的构建 RPATH 找到包里的 `lib/`；Linux 上 `KuiC::C` 还给链接器 `-rpath-link`，以便解析
  `libkui_c` 依赖的 `libkui`。
- 标准示例可以在解压目录直接重建：`cmake -S examples/canonical -B build -DCMAKE_BUILD_TYPE=Release -DKuiC_DIR=<包>/cmake`。

## C 接口层的源码

`src/` 是 `kui_c` 的实现，`tests/`（C 测试）与包根 `CMakeLists.txt` 是 KUI 团队构建、测试它的工程。
它要 `find_package(Kui)`，即原生 C++ SDK（`kui-cpp-sdk`）的头文件与导入库：

```powershell
cmake -S . -B build-kui-c -DKui_DIR=<kui-cpp-sdk 解压目录>/cmake
cmake --build build-kui-c --config Release
```

原生 C++ SDK 目前不公开，所以这份源码对你是参考材料（看清某个 C 函数怎样对应到引擎），**用不着自己构建**：
包里 `bin/` / `lib/` 的 `kui_c` 就是用这份源码构建的。每次发版都会按这份 `CMakeLists.txt` 重新构建 `kui_c`，
核对导出函数与 `abi/kui_c_3.exports` 完全一致，并跑 `tests/` 里的全部 C 测试。

## 系统要求与已验证的工具链

| 项目 | 说明 |
|---|---|
| Windows 最低系统 | Windows 10 1507（build 10240）x64，另需 VC++ 2015–2022 x64 运行库；视频播放需 1703（build 15063）起（随包 FFmpeg 所限；更早的系统**不支持视频**——不加载视频插件，`<video>` 走媒体错误路径：`error` 事件、`networkState` = 3、`MediaError` 码 4，有 poster 照常显示；音频与其余功能不受影响）；1703 之前 DPI 感知降为 Per-Monitor V1 |
| 编译器 | Windows x64：MSVC 2022、clang-cl 22；Linux x64：gcc（Debian 12，g++ 12）；macOS arm64：Apple clang。MinGW 没有验证，不在支持范围内 |
| 你的工程用的 CRT（Windows） | `/MD`、`/MDd`、`/MTd` 都实际运行过 |
| 语言 | 纯 C11（C++17 的 Wrapper 在单独的 `kui-cpp-wrapper-sdk` 包里，同样的组合另外检查） |
| 运行库 | 只有 Release（Windows 带导入库），不带符号；你的 Debug 配置同样链接它 |

每次发版都在解压后的包上重新编译全部示例（Windows 上 Release 与 Debug 各一遍）、`extensions/hello/` 与音频插件，核对它们的导出，
并运行一批代表程序；示例包里的预编译程序逐个启动过。Linux / macOS 包同样在解压目录重建全部示例、hello 扩展、音频插件和
`kui_c` 并运行代表程序；macOS 上带窗口的示例还没有逐个在真机上启动检查。

## 平台差别与已知限制

Windows 版功能最全；托盘、无边框窗口等功能在三个平台上不完全一样。逐条的已知限制见官网
[已知限制](https://k-ui.cc/zh/compat/kind/known-issue/)，各平台的差别见[路线图](https://k-ui.cc/zh/roadmap/)。

## 版本与兼容

- C 接口的版本号与 KUI 产品版本一致。同一个主版本（3.x）内只增不改：不删除、不修改已有的函数、枚举值和公开结构的布局，
  导出函数以 `abi/kui_c_3.exports` 为准，规则见 [abi/README.md](./abi/README.md)。
- C 接口覆盖的是 KUI 公开的应用开发功能与全部现有示例用到的部分；原生 C++ SDK 的内部渲染类、C++ 继承扩展点和以后新增的
  API 不会自动出现在 C 接口里，新的公共功能按「只追加」的方式补进来。接下来的计划见 [ROADMAP.md](./ROADMAP.md)，
  改动记录见包根 `CHANGELOG.md`。

## License

MIT，见仓库根目录 `LICENSE`。
