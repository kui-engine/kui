# kui_media_audio

`kui_media_audio` 是 KUI 内置 `<audio>` 元素的纯 C11 miniaudio 后端。它使用独立的
`kui_media_*` C ABI，不链接 `kui.dll` 或 `kui_c.dll`。

从 C/Wrapper SDK 构建：

```powershell
cmake -S . -B build `
  -DKuiC_DIR=<kui-c-sdk 解压目录>/cmake
cmake --build build --config Release
```

正式 C SDK 包内的本目录已携带固定版本的 `third_party/miniaudio/miniaudio.h` 与
许可证，解压后无需额外下载；仓库源码树也会自动发现根 `third_party/` 下的版本。
放在别处的 miniaudio 用 `-DMINIAUDIO_DIR=<含 miniaudio.h 的目录>` 指定。

自动化测试应设置 `KUI_MEDIA_NO_DEVICE=1`，只验证 ABI、解码和状态机；真实声卡、设备
切换和驱动关闭需在交互环境设置 `KUI_MEDIA_NO_DEVICE=0` 单独验证。

无设备模式（`KUI_MEDIA_NO_DEVICE=1`，或没有声卡 / 设备没起来时的回落）没有设备线程拉数据，播放位置靠宿主每帧调用
`kui_media_audio_tick(player, dt)` 去泵进程级的混音引擎。插件把它当作一个跟着单调时钟走的「虚拟设备」：每次调用只推进
自上次推进以来真实经过的时间（同一帧里 N 个播放器的 N 次调用合起来仍是一帧的时间，位置跟着真实时间走）；`dt`（宿主传
真实经过的**秒**数）只在虚拟设备空闲超过 0.5 秒之后的第一次推进里当步长用。所以测试要看到位置前进就按真实时间 tick
（忙等），背靠背的 tick 合起来只推进微秒级的时间，不要依赖「每次 tick 前进 dt」。

后台装载：插件导出 `kui_media_audio_loadThreadSafe()`（返回 1，契约见 `kui/media/kui_media_api.h`），宿主据此把 `<audio src>` 的元数据装载
（`kui_media_audio_load`）放到它自己的工作线程里做，主线程不再为 N 个 `<audio>` 在同一帧里各读一遍文件。`kui_media_audio_load`
内部用一把互斥锁串行化 `ma_sound` 的初始化：miniaudio 的资源管理器在「同一个文件的两次同步加载同时进行」时不会让后到的等先到的读完
（节点仍是 `MA_BUSY` 它就往下走，返回 `MA_INVALID_ARGS`），而页面上的多个 `<audio>` 常常指向同一个文件；串行化之后后台的几次装载排队，
仍然不卡主线程。不导出这个函数（或返回 0）的插件宿主照旧在主线程同步装载。
