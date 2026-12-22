# KUI C SDK - Changelog

C ABI 的版本号跟随 KUI 产品版本（根 `VERSION`）。从 3.61.8 起，本文件与根 `CHANGELOG.md`、
`sdk/CHANGELOG.md`、`sdk/cpp/CHANGELOG.md` 一样在每次发版时把 `[Unreleased]` 提升为版本段。
源码 C++ Wrapper 与 C ABI 同一版本线，它的变更也记在这里；C 包（`kui-c-sdk`）与 Wrapper 包（`kui-cpp-wrapper-sdk`）
都随带本文件。

## [Unreleased]

---

## [3.62.1] - 2026-12-20

这一版是修复版：C ABI 与 C++ Wrapper 的接口没有变化（导出仍是 616 个，已有导出不变），已有代码不用改。运行库带上了下面的引擎修复，对 C、C++ Wrapper、Go、Rust 程序同样生效。

### 行为变化

- **`[KUI-LAYOUT-GUARD]` 诊断行里的 `max_boxes=` 现在是这一趟实际的预算**：以前恒为 `50000`。每趟布局的工作量预算现在随页面大小放宽（见下面「Fixed」第一条），大页面上这个数会更大。行的格式不变；按 `max_boxes=50000` 匹配日志的脚本要改成读数值。

### Fixed

- **长列表、长表格排得更快，上万行的普通 DOM 表格能完整排出**：
  - 「头部固定 + 主体撑满」的 flex 页面里，列表尾部追加一行、删掉最早的一行时，不再把整列重排一遍，只排新增的行：1000 行的日志流到上限后，每次追加从约 63 ms 降到约 7.5 ms。条件是撑满的那一层写 `flex:1 1 auto`（或 `flex-grow:1`）和 `min-height:0`（它自己是滚动容器时可以不写 `min-height`），同一个 flex 容器里的其余子项不伸也不缩（`flex:none` 或 `flex:0 0 <长度>`）。头部按内容定高、又保留默认的 `flex-shrink:1` 时不满足这个条件，长列表的首次排版会明显更慢；固定的头部写 `flex:none` 即可。
  - 普通 DOM 长表格（`overflow-y:auto` 的表体、每行一个块级盒）首次排版不再每行排两遍。
  - 每趟布局的工作量预算改为随页面大小放宽：max(50 000, 4 × 这一趟开始时的布局盒数)。以前每行 `display:flex`、6 格的表格到 1 500 行就排不完，表格之外的统计卡、侧栏也跟着不完整；现在 1 万、2 万行都能完整排出。盒很少、却被反复排成千上万次的失控页面，预算仍是 50 000，保护与以前相同。
  - 仍然超出预算时，只截短耗尽预算的那一块（通常是表体，保留已排完的前若干行），其余部分照常排好；`<table>` 按行组截断。截断后哪些几何可信，见包内 `docs/positioning_and_benchmark.md` §4.6。
  - 代价：大表格的首次排版时间与内存随行数线性增长，不再停在预算处。同类页面 1 万行首次排版约 1.5～2.1 s，5 万行约 7.5 s，期间界面不响应；内存每行约 51～72 KB。超过约 1 万行的列表和表格仍建议用 `VirtualList` 的池模式。
  - 下面的环境变量设为 `1` 可以分别回到旧行为：`KUI_DISABLE_LAYOUT_BUDGET_SCALING`（预算固定为 50 000）、`KUI_DISABLE_LAYOUT_BUDGET_LOCAL_TRUNCATION`（超出预算后不截短重排）、`KUI_DISABLE_SCROLL_OVERFLOW_EARLY_EXIT`（表体每行排两遍）、`KUI_DISABLE_FLEX_IRRELEVANT_BASE_TRIAL_SKIP`（尾部追加时整列重排）。
- **核心库自报的提交号与源码一致**：Windows 上 `kui.dll` 的版本信息（ProductVersion，形如 `3.62.1+<提交号>`）与 Linux / macOS 上 `libkui.so` / `libkui.dylib` 里的构建身份，现在在每次构建时取源码的提交号。以前 3.62.0 的 Windows 包自报的是比实际源码早的提交，Linux / macOS 包自报 `unknown`。
- **包内 `verify_package.py` 多核对一项**：`BUILD_INFO.txt` 的 commit 必须与包里每一份核心库（`kui.dll` / `libkui.so` / `libkui.dylib`）自报的提交一致，不一致算失败。它只多打一行 `提交：BUILD_INFO=…  <库>=…`，原有的输出不变。拿这个脚本去查 3.62.0 的包会报这一项不一致：那是 3.62.0 的核心库自报的提交本来就不对，包里的程序与库本身没有问题。


---

## [3.62.0] - 2026-12-15

C 包（`kui-c-sdk`）与 C++ Wrapper 包（`kui-cpp-wrapper-sdk`）3.62.0 的变化。C ABI 新增 124 个导出（492 → 616，3.x 内只追加，已有导出不变）。「行为变化」一节也列了引擎本身的行为变化：页面、CSS、事件与 Lua 脚本的行为对 C、C++ Wrapper、Go、Rust 程序同样生效。每条写了旧行为、新行为，以及要不要改代码或页面。

### 行为变化

#### C ABI、C++ Wrapper 与插件接口

- **`kui_document_load_html_file` 打不开文件时返回 `KUI_ERR_IO`**：以前返回成功、窗口空白；C++ Wrapper 现在抛异常。要改：检查返回值。Windows 上含中文等非 ASCII 字符的路径现在能打开。
- **`kui_element_focus` 对不可聚焦的元素什么都不做**：以前没有 `tabindex` 的普通 `<div>` 也能拿到焦点。要改：需要聚焦的普通元素加 `tabindex="-1"`。
- **`kui_element_dispatch_event` 对不在文档里的元素返回 `KUI_ERR_INVALID_ARG`**：以前返回成功并运行监听器，与头文件的约定不符。依赖旧行为的要改。
- **`KuiCResizeEntry` 的 `content_x` / `content_y` 按头文件说的从边框盒算起**：以前给的是从内边距算起的偏移（例如 (8,8)，现在是 (10,10)）。元素作 root 的 IntersectionObserver 按 root 的内边距区域判定，相交比例可能变低。读这几个值的要复核。
- **窗口释放时结束文档里绑在它上面的东西**：`kui_window_release` 时 WebGL 画布进入丢失状态、原生 GL 画布收到 `KUI_GLCANVAS_EVENT_LOST`、文档的扩展被卸载（同 `kui_document_unload_all_extensions`），之后 `kui_document_extension_is_loaded` 得 0。好处是窗口与文档句柄可以按任意顺序释放（以前先窗口后文档、页面里有 WebGL 或 3D 扩展时进程卡死）。窗口释放之后，这个文档里的扩展与 WebGL 画布不能再用。原生 GL 画布的事件回调是在 `kui_window_release` 里面被调用的，回调与它的 `user_data` 属于画布元素（`kui_glcanvas_release` 放掉句柄不撤回调）：`user_data` 要一直有效到回调被清掉 / 替换或 `release_fn` 运行，指向已返回函数里局部变量的要在返回前清掉回调（`kui_c.h` 第 21 节写明了这一点）；C++ Wrapper 按引用捕获局部变量的 `setEventCallback` 回调同理。
- **C++ Wrapper：文档的包装全部释放后，元素上的监听器不再触发**：以前给元素加过监听器的文档连同监听器一直留到进程退出（引用环）；现在最后一个文档包装释放时先撤销全部元素监听器再释放文档。还拿着元素包装、指望它的监听器继续触发的，要留着一个文档包装。
- **`KuiWindowProps` 的最小 / 最大尺寸、`always_on_top`、`opacity`、`maximized` 在建窗时生效**：以前 Windows / Linux 上这几个字段静默无效（Windows 已验证，Linux / macOS 同样改了、尚未验证）。`transparent` 也生效了：逐像素透明的窗口，页面没画东西的地方透出桌面（Windows；Linux / macOS 按同一设计实现，尚未验证）。以前设了这些字段、却依赖它们不生效的程序会看到变化。
- **媒体插件协议：`tick` 的 `dt` 是秒**：以前无设备模式下宿主把毫秒差当秒传，单个 `<audio>` 的位置比真实时间快约 10 倍。自己写的媒体插件若按毫秒理解 `dt` 要改。
- **视频插件可以交出比源尺寸小的静态画面**：声明了 `kui_media_video_setDisplayHint` 的插件，装载后的第一帧与暂停中 seek 的目标帧按显示尺寸交出（随包的 `kui_media_video` 已声明）。直接读帧的宿主要用帧自己的 `width` / `height` / `stride` 画图，用 `getWidth` / `getHeight`（源尺寸）做布局。
- **扩展宿主改用视口坐标**：页面或祖先滚动容器滚动之后，派给扩展元素的鼠标 / 滚轮局部坐标、`setImeCandidatePos` 的候选框位置、`invalidateRect` 的脏区以前差一个滚动量，现在正确。自己补偿过滚动量的扩展要去掉补偿。
- **扩展登记的 `onIntrinsicSize` 参与布局**：以前没写 CSS 尺寸的扩展元素是 0×0，现在按回调给的尺寸排。`flex: 1` 里的编辑器要写 `min-height: 0`。
- **扩展与媒体插件读得到进程里设置的环境开关**（`KUI_MEDIA_NO_DEVICE`、`KUI_EXT_3D_DISABLE_ZERO_COPY` 等）：以前各自的 C 运行库只看到启动时的环境。

#### 页面与事件

- **`window` 上的监听收得到冒泡上来的 DOM 事件，也有捕获阶段**：以前 `window` 收不到 `keydown`、`click` 等；全局快捷键、点外面关闭、窗口级滚动捕获现在按浏览器工作。`window` 上的 `focusin` / `focusout` 要看 `e.target`。
- **`click` 的目标是按下目标与松开目标的最近公共祖先**：以前是松开处的元素；指针被捕获时是捕获目标。依赖旧目标的页面要改。
- **Enter / Space 能激活按钮、复选框、单选框、`<summary>` 与链接**：以前键盘没反应。自己在 `keydown` 里也处理了这些键的，会多触发一次。
- **派发 `keypress`，并补上旧式的 `keyCode` / `charCode` / `which`**：以前没有 `keypress`。取消它能阻止输入。
- **Tab 先派 `keydown`，没被取消才移动焦点**：页面可以用 `preventDefault` 接管 Tab。
- **点击聚焦沿祖先找可聚焦的元素**：点按钮里的 `<span>` 聚焦按钮（以前失焦到 body）；Tab 从点击处或上次的焦点继续。
- **`mousedown` / `pointerdown` 里的 `preventDefault` 生效**：取消后这次按下不聚焦也不失焦、不放光标或拖选、不开始文本选择、不拖 range 滑块、不打开下拉与候选、不开始拖放（`click` 及其默认动作照常）；取消 `pointerdown` 后，这次按下期间不再派兼容的 `mousedown` / `mousemove` / `mouseup`（`pointermove` / `pointerup` / `click` 照常）。以前引擎不看返回值。依赖「取消了 pointerdown 照样收 mouse 事件」的页面要改。
- **指针事件按浏览器派发**：多键同按时只派 `pointermove`，`pointerdown` / `pointerup` 只对应第一个键按下与最后一个键松开；新增 `pointerover` / `pointerout` / `pointerenter` / `pointerleave` 与 `pointercancel`；指针被捕获时兼容的 `mousemove` / `mouseup` 也投给捕获目标；`mouseenter` / `mouseleave` 不冒泡，逐个派给进入或离开的元素。
- **`scroll` 事件**：元素滚动不冒泡（祖先只有捕获阶段的监听收到），页面滚动到达 `window`。
- **短页面下方没有盒的空白处命中 `<html>`**：以前那里不派鼠标事件；`elementFromPoint` 与点空白处失焦按浏览器工作。
- **按下后拖出窗口再松开，`mouseup` 投给 `<html>`；失去鼠标捕获时取消这次按下**：以前页面会停在「按下」状态。
- **表单控件的 `input` / `change` 冒泡**，`<select>` 也派 `input`；文本框 / 文本域在失焦或回车时派 `change`（以前从不派）；用键盘调 range 先派 `input` 再派 `change`。
- **拖放按 HTML 的处理模型**：页内拖放和从系统拖入文件，都要在 `dragover` 里 `preventDefault` 才会派 `drop`；`drop` 之后不再派 `dragleave`。以前不管 `dragover` 都派 `drop`。要改：接收拖放的页面在 `dragover` 里调 `preventDefault`。
- **输入法提交时 `compositionend` 只派一次**（以前两次）；对扩展元素键入一个字符只派一次 `input`（以前两次）。
- **文档只能有一个根元素、不能挂文本**：往文档上追加第二个元素或文本会失败（C++ 返回 `nullptr`，Lua 抛错）。`appendChild` / `insertBefore` / `replaceChild` 改树之前先检查（不会再连成环）；插入 `DocumentFragment` 时搬入它的子节点。
- **HTML 解析更接近浏览器**：表格之外的 `<tr>` / `<td>` 等开始标签被忽略，重复的 `<html>` / `<body>` 合并属性；`<title>`、`<textarea>`、`<xmp>`、`<iframe>` 等的内容按文本解析；`<option>` / `<optgroup>` 补上隐含的结束标签；`innerHTML` 按上下文元素解析（`<textarea>` 里的标签成为文本）。
- **`textContent` 不再把注释内容拼进去**；`class` 属性按 ASCII 空白分词（TAB、换行也是分隔）；通过 CSSOM 写的内联样式同步回 `style` 属性（`cloneNode`、`outerHTML` 不再丢掉脚本写的样式）。

#### 表单控件

- **`<select>` 的选中态按 HTML 的 selectedness 模型**：选中跟着 `<option>` 元素走（以前按序号）；`select.value = x` 只按选项的 `value` 匹配（以前显示文字也能匹配）；`cloneNode` 不复制运行时选中态；`size` > 1 的单选 `<select>` 是原地的列表框（点一行就选中，不再弹下拉）；`<select multiple>` 是原生多选列表框；下拉弹窗有完整的键盘操作（收起时 Space / Enter / Alt+↓ / F4 打开，方向键直接选相邻项；开着时方向键与键入查找只移动高亮，Enter / Tab / Escape / 点弹窗外才提交）。依赖旧行为的页面要复核。
- **`<input>` 的 `value` 按各 type 的规则清洗**：`maxlength` 不再截断程序赋值；range 的值夹在范围内并按 `step` 对齐。
- **表单重置回到默认值**：`<textarea>` / `<input>` 有了「值被改过」标记，重置时回到 `defaultValue`。以前重置就是清空。依赖「重置即清空」的页面要改。
- **每一种用户编辑都先派可取消的 `beforeinput`**（以前只有键入才派）；给文本框赋新值后光标移到末尾。
- **`<label>` 按规范转发点击**：点 label 里的子元素、点没有 `for` 的 label 里的控件都会转发。
- **文件、颜色、日期时间选择器在 `click` 时打开**（以前按下就打开，`click` 被取消也会打开）；日期时间控件可以用键盘打开选择器。

#### CSS 与绘制

- **CSS 属性名不区分大小写**：以前大写的属性名整条被丢弃。
- **`:focus-visible` 按输入方式匹配**：鼠标点击聚焦不再匹配，只有键盘聚焦才匹配。要改：靠点击后出现焦点环样式的页面。
- **`<video>` 默认 `object-fit: contain`**：以前拉伸铺满。要旧效果写 `object-fit: fill`。
- **`color-mix()` 按预乘 alpha 混合**：与透明色混合不再偏暗，带逗号的写法能解析，`oklab` 按 OKLab 算。为旧的偏暗效果调过颜色的页面要复核。
- **选择器列表的特异性取命中项里最高的那个**（以前取第一个命中的）。
- **媒体查询**：支持 level-4 的范围写法；无效或未知的条件不再恒成立；`rem` 按 16px 换算。
- **认 `-webkit-` 前缀的旧式渐变与 `-webkit-mask-composite`**；遮罩真正生效，`mask-mode` / `mask-composite` 逐层计算。以前这些写法被丢弃或整块可见。
- **以十六进制色开头的 `linear-gradient(...)` 不再整条被丢**；`foodeg` 这类无效角度写法现在整条无效。
- **层叠顺序按 CSS 2.1 附录 E**：`overflow: hidden` 的定位容器里、透明包装里 `z-index` 为正的定位元素，画序与命中测试和 Chrome 一致。
- **滚动容器**：内容决定宽度的滚动容器把自己的竖向滚动条算进宽度（以前内容被挤窄并多出横向滚动条）；自动高度加 `max-height` 的滚动容器出滚动条时让出滚动条的位置（文字可能多折一行）；grid 里 `overflow: hidden` 的项自动最小尺寸为 0。
- **其它值的解析**：`scroll-padding` 认百分比与 `auto`，`perspective-origin` 认一、二、四值写法，`z-index: auto` 能覆盖前面写的数字 `z-index`，圆角有一轴为 0 时计算值保留两轴。
- **WebGL 页面的 GL 状态不再被宿主画窗口时改掉**：没设过的状态取规范默认值。以前靠宿主恰好开着混合（BLEND）的页面要自己 `enable`。
- **Canvas 2D 按规范**：同一个 `<canvas>` 的 `getContext("2d")` 返回同一个上下文；路径在构建时就套用当时的变换（以前到 `fill` 时才套）；`font`、`measureText`、`lineDashOffset` 按规范。在非单位变换下做命中测试的页面要复核。

#### 动画

- **运行中改 `animation-play-state`、`animation-duration`、`animation-iteration-count`、`animation-direction` 等对正在跑的动画生效**（以前被忽略），原地更新、不重启。
- **关键帧按规范求值**：`@keyframes` 里的 `var()` 按动画元素的自定义属性代入；transform 的百分比平移按元素自己的边框盒算；相对单位（`em`、`vw` 等）按元素与视口求值并随它们变化；关键帧里写的缓动按区间套用（以前套在整个迭代上，反向播放加非对称缓动的节奏会变）；回弹类缓动不再被夹住。
- **颜色按预乘 alpha 插值**：淡出到 `transparent` 中途不再发暗。
- **更多属性能平滑过渡**：perspective-origin、background-size、object-position、vertical-align、mask-position / mask-size 与 gap decoration 的 inset 等长度 / 百分比属性（`scroll-padding` / `scroll-margin` 与 Chrome 一样离散），圆角、text-indent、字间距、transform-origin 在 px 与百分比之间按 `calc()` 插值（`getComputedStyle` 的输出形态随之变化，例如 inset 报 px）。以前直接跳到终点或中途跳变。
- **`display: none` 的子树不再随样式刷新逐个解析**：重新显示时不从隐藏前的旧值开始过渡（与 Blink 一致）。

#### Lua 脚本

- **Lua 绑定按浏览器的写法**：IDL 属性在 Lua 里也是属性（`window.innerWidth`、`devicePixelRatio`、`title` 等读到的是值，`window.innerWidth()` 会报错），`querySelectorAll` / `getElementsBy*` / `childNodes` 等集合统一是 0 起始的 NodeList。要改：旧的方法写法与 1 起始的下标。旧的方法写法（`el:parentElement()`、`document:documentElement()`、`window:isMaximized()` 等）直接调用会报 `attempt to call …`，**写在 `pcall` 里时不会报错，只会静默得到 nil**，功能悄悄失效，升级时要特别检查 `pcall` 包着的调用：搜 `:parentElement()`、`:ownerDocument()`、`:children()`、`:childNodes()`、`:attributes()`、`:cssRules()`、`:body()`、`:head()`、`:documentElement()`、`:length()`，以及 `window.innerWidth()`、`window:isMaximized()` 这类把窗口属性当函数调的写法。
- **`firstChild` / `lastChild` / `nextSibling` / `previousSibling` 返回任意节点**（含文本与注释），以前跳过非元素节点（等同 `firstElementChild`）。要改：想要元素的用 `firstElementChild` 一族。
- **`replaceChild` 返回被换下来的旧节点**（以前返回新节点）。依赖旧返回值的要改。
- **`el:dispatchEvent(type, opts)` 走完整的捕获 / 目标 / 冒泡**，`bubbles` 默认 false，返回是否没被取消。要改：靠祖先委托收这类事件的，派发时传 `bubbles = true`。
- **`el:click()` 与真实点击走同一套激活行为**（提交 / 重置表单、`commandfor`、`<a href>`），产生的 `click` 事件 `isTrusted` 为假。
- **`document:addEventListener` 挂在文档自己身上**（`currentTarget`、`eventPhase` 随之改变，收得到页面滚动）；`window.scrollTo` / `scrollBy` / `scrollX` / `scrollY` 作用于视口（以前读写 `body`）。
- **`requestAnimationFrame` 的时间戳与 `performance.now()` 从文档的时间原点算**（以前是开机以来的毫秒数），新增 `performance.timeOrigin`。
- **`<datalist>.options` 是 `<option>` 元素的活集合**（以前是行表快照）；`option.selected` 读当前状态；给 `<select>` 程序赋值不派 `change`。
- **Lua 持有的节点、样式表与规则一直有效**，解绑文档后再用旧值得到 Lua 错误（以前可能崩溃）。

#### 媒体

- **元数据在后台线程装载，设 `src` 或调 `load()` 就开始**：以前到第一次 `play()` 才装载、而且在主线程。要读时长等信息的，等 `loadedmetadata`。不想预先装载的写 `preload="none"`。
- **`<audio>` 改音量 / 静音推给播放器并派 `volumechange`**；`muted` 属性只决定初始值。
- **`<video>` 画 poster，没有 poster 时显示第一帧，暂停中 seek 显示目标帧**（以前黑底）。
- **播放中解码出错会派一次 `error`**，`kui_media_get_error_code` / `kui_media_get_error_message` 读得到原因。
- **视频插件不再限制最多 8 个播放器**（以前第 9 个起没有画面），可以用环境变量 `KUI_VIDEO_MAX_PLAYERS` 设上限。
- **Windows 10 1703 之前不支持视频**，`<video>` 走媒体错误；`kui.dll` 本身能在 Windows 10 1507 起加载。

#### 平台与窗口

- **Windows 文件对话框**：`default_path` 压过系统记住的「上次用过的文件夹」，保存对话框带过滤器与默认文件名，用的是新式对话框。按旧控件 id 驱动对话框的自动化要改。
- **Windows 上的定时器不再早于截止时间触发**（以前可能早约 5 ms，现在偶尔晚约 10 ms）。
- **Windows：无边框窗口最大化后不再盖住任务栏**（`max_width` / `max_height` 与工作区取较小者）；全屏仍铺满整块显示器。

#### 包与示例

- **快速示例换成四种语言同一份 11 个，程序名变了**：C 是 `kui_c_example_01_dom_basics` … `kui_c_example_11_devtools`，C++ Wrapper 是 `kui_cpp_quickstart_01_dom_basics` … `kui_cpp_quickstart_11_devtools`。C 的 11 个旧名（`kui_c_example_hello_world`、`kui_c_example_window_demo`、`kui_c_example_lua_dom_demo` 等）与 C++ Wrapper 的 `kui_cpp_demo` 不再有，按旧名启动示例的脚本要改。
- **示例包少了 6 个程序、多了 3 个**：`kui_c_advex_host`、`kui_c_repro_kui011`、`kui_c_script_example`、`kui_c_html_loader_rs` / `_lp` / `_all` 不再提供（它们是测试与开发工具）；新增 API 巡览 `kui_api_canvas2d`、`kui_api_canvas_gl` 与 `kui_interop_example`。C++ Wrapper 不提供 `kui_html_loader`。
- **C 包与 C 示例包不再带 `script_html/`**：那 99 个 Lua 测试页只给已移出的 `kui_script_example` 用。

### Added

- **Canvas 2D（`kui_c.h` 第 20 节，93 个导出）**：`kui_canvas2d_get` / `kui_canvas2d_release`（同一画布始终同一个上下文）、`kui_canvas_set_backing_size` / `kui_canvas_get_backing_size` / `kui_canvas_read_pixels`；状态与变换（`save` / `restore` / `reset`、`translate` / `rotate` / `scale` / `transform` / `set_transform` / `reset_transform` / `get_transform`）；样式（纯色 RGBA 与 CSS 字符串、渐变、图案 `kui_canvas_pattern_create` / `kui_canvas_pattern_release` 与 `set_fill_pattern` / `set_stroke_pattern`）、线型（宽度 / 端点 / 连接 / 斜接限制 / 虚线 / 偏移）、`global_alpha` / 合成操作 / 阴影 / 图像平滑 / 滤镜 `kui_canvas2d_set_filter_css`；矩形、路径（`begin_path` … `clip`，含 `arc_to` / `ellipse` / `round_rect`）；路径对象 `kui_canvas_path_*`（verb + 点数组整批追加、SVG 路径数据、`kui_canvas_path_clone` / `kui_canvas_path_add_path`）与 `fill_path` / `stroke_path` / `clip_path` / `append_path`；渐变对象 `kui_canvas_gradient_*`；文字 `set_font` / `fill_text` / `stroke_text` / `measure_text`；图像 `kui_canvas_image_*`（含内存里的编码图像 `kui_canvas_image_create_encoded`、元素图源 `kui_canvas_image_from_element`）与 `draw_image` / `kui_canvas2d_draw_element` / `get_image_data` / `put_image_data`（RGBA8 非预乘 / BGRA8 预乘）；命中测试 `is_point_in_path` / `is_point_in_stroke` / `is_point_in_path_object` / `is_point_in_stroke_object`；离屏画布 `kui_canvas_offscreen_create`（返回 `KuiCanvas2D*`，`kui_canvas2d_release` 销毁）/ `kui_canvas_offscreen_to_image`；状态读回 `kui_canvas2d_get_state` / `get_state_string` / `get_line_dash`。错误约定：HTML 规范静默忽略的值（NaN、越界、非正线宽）返回 `KUI_ERR_INVALID_ARG`，写坏的颜色 / 字体 / SVG 数据返回 `KUI_ERR_PARSE`（状态不变），编码字节解不出来是 `KUI_ERR_PARSE`，`<img>` 还没有图是 `KUI_ERR_NOT_FOUND`，GL 画布当图源是 `KUI_ERR_NOT_SUPPORTED`。C 测试增至 8 个（新增 `test_kui_c_canvas`，含同一幅画面经 Lua 与经 C 逐像素相同的对照）。C++ Wrapper：新头 `kui/html/canvas_rendering_context_2d.h`（`Element::context2D()`、`CanvasGradient` / `CanvasPattern` / `CanvasPath2D` / `CanvasImageBitmap` / `CanvasImageData` / `OffscreenCanvas`，名字与原生 C++ 一致；C ABI 拒绝的调用抛 `kui::Error`，写坏的颜色 / 字体 / SVG 返回 false；与原生的差异写在头注释与 `cpp_wrapper/README.md`）。
- **原生 GL 画布（`kui_c.h` 第 21 节，11 个导出）**：宿主用自己的 OpenGL 直接画进 `<canvas>`。`kui_glcanvas_is_supported` / `_get`（`KuiGLCanvasOptions`：深度 / 模板、`auto_size`、`msaa_samples`）/ `_release`（同一画布始终同一个上下文）、`_set_draw_callback` / `_set_event_callback`（`KuiGLCanvasEvent`：LOST / RESTORED / RESIZED）、`_request_frame`、`_set_continuous`、`_begin` / `_end`（回调之外的显式一帧）、`_get_proc_address`、`_get_info`（GL 版本 / 渲染器 / 厂商 / 最大纹理 / 采样数）。尺寸与读像素复用第 20 节的 `kui_canvas_set_backing_size` / `kui_canvas_get_backing_size` / `kui_canvas_read_pixels`。Windows（WGL）与 Linux（X11 / GLX）在真 GPU 渲染器上可用；macOS、CPU 渲染与软件 OpenGL（GDI Generic、Mesa llvmpipe 等）上 `is_supported` 为 0、`get` 返回 `KUI_ERR_NOT_SUPPORTED`，画布不被锁定，仍能取 2D 上下文。只用于测试的环境变量 `KUI_GL_CANVAS_ALLOW_SOFTWARE_GL=1` 放行软件 OpenGL；`KUI_DISABLE_GL_CANVAS_ZERO_COPY=1` 强制 WebGL 与原生 GL 画布走 CPU 回读。Linux 上 `kui_glcanvas_get_proc_address` 对任何名字都可能给出非空入口（GLX 的规则），成功不等于驱动真有这个函数。C 巡览示例 `api_tours/canvas_gl` 覆盖全部 11 个导出；C++ Wrapper 同步。
- **虚拟列表池模式（4 个）**：`kui_virtual_list_create_pooled(container, const KuiCVirtualListPoolConfig*, out_list)` 固定一批行元素，滚动时原地重新绑定数据，不创建 / 销毁 DOM 节点。`create_row`（返回新建的行元素，或你自己 `kui_element_retain` 过的元素，列表接管这一份引用；每个槽位只在建池或池扩大时调用一次）与 `bind_row` 必填，`unbind_row` 可为 NULL；`item_height <= 0` 取默认 32（只支持固定行高）；创建返回前已建好池并绑定首屏。池大小 = `min(总项数, ceil(视口高 / 行高) + 1 + 2 × overscan)`，只增不减，第 `i` 项永远落在槽位 `i % pool_size`。回调里的 `row` 是借用句柄，只在回调期间有效；回调里再调会改列表的 `kui_virtual_list_*` 是空操作（返回 `KUI_OK`），只读调用不受限。`kui_virtual_list_refresh_index(list, index)` 只重绑某一项所在的行；`kui_virtual_list_index_of_element(list, element, &index)` 返回元素所属行显示的数据下标（不在任何行里时 -1 且返回 `KUI_OK`）；`kui_virtual_list_get_stats(list, KuiCVirtualListStats*)` 取 `pool_mode` / `pool_size` / `rows_created` / `row_binds` / `window_updates`。`KuiCVirtualListConfig` 一字节不改，`recycle_pool_max` 字段保留但不再起作用（回收池整套移除，它从未被用到）。C++ Wrapper 的 `VirtualListConfig` 同时设 `createRow` 与 `bindRow` 即走池模式，另有 `VirtualList::refreshIndex` / `indexOfElement`。
- **多选文件对话框（2 个）**：`kui_platform_open_files_dialog(options, &count)` 弹出模态的多选打开对话框（取消：`count` 为 0、返回 `KUI_ERR_NOT_FOUND`），`kui_platform_open_files_dialog_get_path(index, buf, capacity, &len)` 按下标取路径；结果保留到下一次调用，放不进缓冲时返回完整长度与 `KUI_ERR_BUFFER_TOO_SMALL`。`KuiCFileDialogOptions` 的注释写清：`default_path` 是建议路径（已存在的目录 → 打开在那里；`<已存在目录>/<名字>` → 打开在那个目录并预填名字；只有名字 → 只预填名字），压过系统记住的上次文件夹；`filters` 每项是模式（`*.txt;*.md`）或「描述|模式」，打开与保存对话框都认；`allow_multiple` 被这两个导出忽略。C++ Wrapper `Platform::openFilesDialog`。
- **窗口关闭请求（1 个）**：`kui_window_request_close(window, &closed)` 与系统的关闭请求（Alt+F4 / 标题栏的 X）走同一条路：先派发可取消的 `close` 窗口事件（监听器里 `kui_event_prevent_default` 即否决），没否决才关窗。无边框窗口自绘的关闭按钮应当调它。`closed` 为 0 表示被否决，或已有一次请求正在处理（在 `close` 监听器里再调它不会递归）。`kui_window_close` 不变：直接关窗、不派发 `close`。只能在窗口所属线程调用。C++ Wrapper `Window::requestClose()`。
- **主显示器名称（1 个）**：`kui_platform_get_primary_monitor_name(buf, capacity, &len)`（`KuiCMonitorInfo` 没有名字字段）。C++ Wrapper 的 `Platform::primaryMonitor()` 现在带名字（以前恒为空串）。
- **键盘事件旧式字段（2 个）**：`kui_event_key_get_key_code`（keydown / keyup 是虚拟键码：A 键不分大小写恒为 65、Enter 13、Escape 27；keypress 等于 char_code）与 `kui_event_key_get_char_code`（只有 keypress 非 0，是字符的 UTF-16 码元）；`which` 与 key_code 相同，没有单独的导出。非键盘事件返回 `KUI_ERR_NOT_SUPPORTED`。C++ Wrapper 的 `KeyboardEvent` 新增 `keyCode()` / `charCode()` / `which()`。
- **媒体错误（2 个）**：`kui_media_get_error_code`（0 没有错误；4 文件不存在 / 损坏 / 没有可解的流 / 平台不能播；3 播放资源建不起来或播放中解码出错；2 插件报超时；1 保留）与 `kui_media_get_error_message`（`MEDIA_ELEMENT_ERROR: <类别>: <原因>`），读 `<audio>` / `<video>` 的 `error`。失败的装载同时 `networkState` 为 3 并恰好派发一次 `error` 事件，`kui_media_load` / 换 `src` 清空。C++ Wrapper `Element::mediaErrorCode()` / `mediaErrorMessage()`。
- **检查器模式（Inspect Element，5 个）**：`kui_document_set_inspector_enabled` / `kui_document_get_inspector_enabled` / `kui_document_set_inspect_callback`（`KuiInspectFn`）与 `kui_window_devtools_push_inspect_element` / `kui_window_devtools_launch_browser`。打开后右键菜单出现「Inspect Element」，选中时在主线程调回调，参数是右键的元素（借用句柄，要留着就 `kui_element_retain`）与右键的视口位置；回调里通常让窗口的 DevTools 选中该元素并用默认浏览器打开（两者都要求 DevTools 服务在运行，否则 `KUI_ERR_NOT_FOUND`）。开关与回调随 `kui_document_load_html` 保留。C++ Wrapper 在 `EventDispatcher` 与 `DevToolsServer` 上。
- **输入事件字段（3 个）**：`kui_event_input_get_data` / `kui_event_input_get_input_type` / `kui_event_input_get_is_composing`，读文本框 / 文本域 `beforeinput` / `input`（以及 `composition*`）事件的 `data` / `inputType` / `isComposing`。range、复选框、选择器的 `input` 是普通事件，返回 `KUI_ERR_NOT_SUPPORTED`。C++ Wrapper 新增 `kui::InputEvent`（监听回调可以直接接收 `InputEvent&`）。
- **媒体插件协议的三个可选导出**（`kui/media/kui_media_api.h`，只追加，旧插件 / 旧宿主不受影响）：`kui_media_audio_loadThreadSafe()` / `kui_media_video_loadThreadSafe()` 返回非 0 表示插件的 `load` 可以在宿主的工作线程里调用，宿主据此把元数据装载放到后台（随包的 `kui_media_audio` 已声明）；`kui_media_video_setDisplayHint(player, width, height)` 让宿主告诉插件画面实际画多大，插件可以按这个尺寸交出静态画面；`kui_media_video_stillState(player)` 报告静态画面请求的进展（0 没有未完成的请求、1 在排队、2 正在产出、负数说不清），宿主只给「正在产出」的请求设期限，没有这个导出的插件仍按「从请求起算 5 秒」。
- **C++ Wrapper 的 `addEventListener` 接受具名的可调用对象**：lambda 变量、`const` lambda、函数对象、`std::function` 都能直接传给 `Element::addEventListener`（带不带 `capture` 都行）与 `Window::addEventListener`（左值拷贝、右值移动）；以前只收临时 lambda、`std::move` 过的对象与函数指针，原生 C++ 同样的写法能编、Wrapper 编不过。

### Changed

- **C 包与 Go / Rust 包用同一个版本号**：3.62.0 起 Go / Rust 的包名、示例包名与 `kui-go` / `kui-rust` 的标签都是 3.62.0（上一版是 3.1.0）。C ABI 与已有导出不受影响。
- **示例构成**：C 示例包 233 个程序 = 11 个快速示例 + 222 个 canonical 示例（206 个与 C++ 原版一一对应、16 个 API 巡览 `kui_c_api_*`）；C++ Wrapper 示例包 232 个 = 189 个原生示例 + 16 个顶层应用 + 16 个 API 巡览 + 11 个快速示例，都由 C++ 原版源码直接编译。每个 C 示例是一个完整的手写 `main.c`，页面与交互和 C++ 原版相同；C 包的 `examples/canonical/` 里不再有 `ports/` 与 `generated/` 目录（程序名、页面名不变）。
- **快速开始指南随 C 包与 C++ Wrapper 包**：包根有 `QUICKSTART.md`、`QUICKSTART.zh-CN.md`、`quickstart/` 与 `docs/media/quickstart.gif`，按解压后的目录写。
- `kui_c.h` 窗口一节写明了窗口释放时结束文档里绑在它上面的东西（见「行为变化」，只改注释；Go / Rust 随包的头同步）。

### Fixed

- **先 `kui_window_release`、再 `kui_document_release`（C++ Wrapper 的 `Window` 析构就是这个顺序）时，带 WebGL 画布或 3D 扩展的页面让进程卡死**：现在窗口与文档句柄可以按任意顺序释放（见「行为变化」）。
- **C++ Wrapper：给元素加过事件监听器的文档在窗口与文档包装都释放后仍不释放**：监听器闭包强引用文档状态、文档状态又持有元素与监听器，形成引用环。现在监听器只弱引用文档；捕获自己元素的闭包不再泄漏；在文档自己的元素监听器里放掉最后一个拥有者时，推迟到这次派发结束后（事件循环或 `Platform::shutdown()`）再释放。
- `kui_devtools_dispatch_mouse_event` 的 `click_count` 大于 0 时按给的连击数注入（以前忽略，按时间推断）。
- `kui_document_get_elements_by_class_name` 可以传多个类名（取交集，以前恒返回空）；鼠标事件有了 page 与 offset 坐标（以前恒为 0）；`gotpointercapture` / `lostpointercapture` 与引擎直接触发的事件有了目标并冒泡。
- `kui_document_extension_get_perf_stats` 记录扩展的 tick / paint 耗时（以前恒为 0）。
- 先绑定脚本引擎、后加载的扩展，扩展元素的 Lua 方法也能用（以前是 nil）。
- Windows：路径里有当前代码页表示不了的字符时，3D 扩展与 DevTools 注册目录可用。
- 引擎的其它修复（接口不变）：
  - 样式：重新显示 `display: none` 的容器时，隐藏期间改过 class、属性、`style` 或子节点的后代不再偶尔停在旧样式（仍不显示或是旧外观；本版新增的隐藏子树跳过样式解析在「显示的同一帧里容器内另有元素变化」时漏解析）。
  - 布局与绘制：滚动容器上方逐帧只变一点点（每帧不到 0.01px）时，滚动锚定不再丢掉这些小位移、可见内容不再一点点下移；一行装不下的长单词断开后 `scrollWidth` 按断开后的行宽算；多行文字的行距与 CSS 行高一致、不再越出盒底；单行文字的小数行高与 Chrome 一致；亚像素溢出不再画滚动条；`content: ""` 的伪元素不再多出一份边框加内边距的高度；只给一边上色的边框三角四个方向都干净；嵌套 flex / grid 里半透明的元素不再画得比浏览器浓；切换 class 之后布局或绘制丢更新的四处缺陷；折叠边框的表格只改边框颜色或线型后会刷新；行内 `<svg>` 的 `width` / `height` 与 `viewBox` 不一致时按规范缩放；祖先挂进树之后才加的 class / id，后代选择器也能认出；后写的声明按顺序覆盖先写的、范围重叠的声明；SVG 路径数据里有杂散字符时解析器不再死循环。
  - 表单与编辑：`<textarea>` 双击选词、三击选段落，`<input>` 双击按离指针最近的位置选词；文本框的词边界按 Chrome（ICU 词断）；`<textarea>` 支持词删除与撤销 / 重做，`<input>` 的撤销按连续键入合并；列表框键入查找、拖选越出边缘的自动滚动速度按 Chrome、滚动条能点轨道翻页与拖滑块、选中项滚进视口；下拉 `<select>` 支持键入查找；`<textarea>` 与列表框的 `scrollTop` / `scrollHeight` / `scrollTo` 等接上它们自己的滚动；datetime-local 选择器按输入框里的值打开；无障碍树里的 `selected` / `checked` 读控件的当前状态。
  - WebGL 与画布：只在初始化时绑定一次的纹理不再被宿主清掉；每帧完整重放顶点属性状态；实例化绘制与 `clearBuffer*` 会标脏；CPU 回读时最后一帧也能显示；WebGL 回读用的缓冲第一次回读时才分配（以前每个画布一建就占约 15.8 MiB，`KUI_DISABLE_GL_CANVAS_LAZY_PBO=1` 回到旧行为）。
  - 媒体：视频的硬件解码设备在进程内共享，播完或暂停久了放掉解码设置；视频墙上排队的视频不再被 5 秒超时放弃；只有文档音频在播时也会回收播完的槽位。
  - `<kui-editor>`：撤销 / 重做之后查找不再读到旧文本；多光标时键盘编辑作用于所有光标。
  - 性能：`clip-path` 里文字的轮廓与路径加缓存；perspective-origin、object-position、mask-position、mask-size 的动画只重画动画元素那一块；`focus()` 在目标样式已是最新时不再整篇刷新样式与布局；虚拟列表滚动时不再每换一行就强制排版一次。

### 补记：3.61.8 公开包里已有的变化

3.61.8 的公开包（2026-11-22 出包）已经带上下面这些变化，当时写在「未发布」段、没有进 3.61.8 的版本段。记在这里补全记录，不是 3.62.0 新增的。

- **C ABI 追加 27 个导出（465 → 492）**：表单控件当前状态 6 个——`kui_element_get_value` / `set_value`（`<input>` / `<textarea>` / `<select>` / `<output>` 的 value，`<progress>` / `<meter>` 的数值文本）、`kui_element_get_checked` / `set_checked`、`kui_element_get_selected_index` / `set_selected_index`（C++ Wrapper 的 `Element::value()` / `setValue()` 走新导出，没有当前值概念的元素退回内容属性，新增 `checked` / `setChecked` / `selectedIndex` / `setSelectedIndex`）；宿主集成 21 个——`kui_window_create_ex`、`kui_window_set_enabled` / `is_enabled` / `process_frame` / `set_devtools_token_auth`、`kui_element_start_momentum_scroll` / `scroll_into_view`、`kui_script_engine_tick_timers`、`kui_event_wheel_get_delta`、`kui_element_add_event_listener_ex`（捕获阶段监听）、`kui_document_set_base_path` / `get_base_path` / `set_render_device_pixel_ratio`、`kui_console_set_enabled` / `set_stderr_output` / `set_min_level`、`kui_stack_trace_install` / `uninstall`、`kui_crash_reporter_install` / `uninstall`、`kui_platform_disable_ime`。
- **预编译示例包**：`kui-c-examples-<版本>-<平台>.zip` 与 `kui-cpp-wrapper-examples-<版本>-<平台>.zip`，带与 SDK 包逐字节相同的运行库，解压即可运行。C 包与 C++ Wrapper 包不再带预编译示例程序、`bin/assets/` 与 `PREBUILT_ARTIFACTS.json`；C 包的 `bin/` 也不再带 hello 示例扩展（用 `extensions/hello/` 重建），Wrapper 包照旧带它。
- **C 包与 C++ Wrapper 包只带公开内容**：Windows 两个包不再带 `bin/debug`、`lib/debug`，Debug 配置链接并部署 Release 版 `kui_c.dll` / `kui.dll`（`/MD`、`/MDd`、`/MTd` 的使用方都照常构建）；`KuiCConfig.cmake` 的 `KuiC_USE_DEBUG_VARIANT` 保留，包里没有 Debug 变体时开 / 关结果相同。C 包带 C ABI 层源码 `src/`、C 测试 `tests/`、`CMakeLists.txt`、`.gitignore` 与音频插件源码 `extensions/kui_media_audio/`（含随附的 miniaudio 单头文件与许可）；`CMakeLists.txt` 要 `find_package(Kui)`（原生 C++ SDK，不公开），公开用户拿它作参考，音频插件可以用包内的 `KuiC::MediaAPI` 直接重建。


---

## [3.61.8] - 2026-11-19

### Added

- `kui_http_client_*` 在 Linux / macOS 上能用了：以前一律返回「HTTP not implemented on this platform」；内核现在用 libcurl
  （Linux，运行期加载发行版的 `libcurl.so.4` / `libcurl-gnutls.so.4`）与 NSURLSession（macOS）实现，状态码、回应体、
  Content-Type、超时、重定向、取消与回调线程的语义与 Windows 相同。C ABI 不变（`T-DEBT-POSIX-HTTPCLIENT-NOT-IMPLEMENTED`）。

### Changed

- 引擎自带的界面文字（内置右键菜单、`<input>` 选择器、文件输入框、macOS 上 `kui_platform_message_box` 的按钮、
  Toast 关闭按钮的无障碍名称、Linux 托盘通知的动作名）随系统界面语言显示：中文系统用中文，其它语言用英文；环境变量
  `KUI_UI_LANGUAGE`（`zh` / `en`）可以覆盖。C ABI 不变。

### Fixed

- 页面里显示着的本地图片文件可以被宿主原地改写（以前 Windows 上写入 / 截断失败，Linux 上截断后解码崩溃）；缓存的图保持读入时的
  内容。缓存中本地图片的编码字节计入进程私有内存，`KUI_MMAP_LOCAL_IMAGE_FILES=1` 回到映射。C ABI 不变。
- GPU 窗口上在帧内（回调里）调用 `kui_window_save_screenshot`：存本窗口最近一次上屏的帧，以前可能存下别的窗口、上一帧或白底
  半成品；这个窗口第一次这样调用时还没有保留的帧，返回失败，从下一次上屏起开始保留（`KUI_GPU_PRESENTED_FRAME_RETAIN_FROM_START=1`
  从窗口创建起保留）。帧外调用本来就会现画一帧抓取，行为不变，也不会让窗口开始保留。C ABI 不变。
- macOS 上 `kui_platform_wait_events(timeout)`：定时器或 `kui_platform_post_to_main_thread` 的回调执行后立即返回，以前要等满
  `timeout`。C ABI 不变。
- Windows 上 `kui_http_client_fetch_*`：连接在回应体收全之前断开以前返回截断的回应体且不报错，现在带错误；
  `kui_http_client_cancel_all` 之后再发的请求立即以 `Cancelled` 结束、不再发出。C ABI 不变。
- Windows 上 `kui_http_client_fetch_*` 的 `timeout_seconds`：以前 4 s 以内都要约 4 s 才超时，现在按给的秒数结束（多久没收到数据，
  与 Linux / macOS 相同）；超时的错误文字改为 `… failed: timed out (no data for <秒> s)`。C ABI 不变。
- Linux 包：`bin/` 里的扩展插件不再带构建机的绝对 RUNPATH，视频插件需要的 FFmpeg 库与 `LICENSE.FFmpeg.txt` 随包放在 `bin/`；
  以前视频插件只在构建机上能加载。`verify_c_sdk_package.py` 在 Linux 上核对包内运行时闭包。C ABI 不变。
- 视频插件随带的 FFmpeg 换成 LGPL 构建（3.61.7 及以前 `bin/` 里的是 GPL 构建）：DLL 名变为 `avcodec-63.dll` 等，旁边附
  `LICENSE.FFmpeg.txt` / `LICENSE.FFmpeg.GPLv3.txt`；`KuiCConfig.cmake` 部署运行时时一并复制两份许可文本。包验收拒绝 GPL / nonfree
  构建。C ABI 不变。
- macOS 包：`bin/` 里的扩展插件不再带构建机的 LC_RPATH，视频插件随带 LGPL 构建的 FFmpeg 与许可文本（以前链接 Homebrew 的
  FFmpeg、包里没有）；`verify_c_sdk_package.py` 在 macOS 上同样核对包内运行时闭包。C ABI 不变。
- macOS 包：`bin/` 下预编译的 hello 扩展与纯 C 音频插件的 LC_RPATH 改为 `@loader_path/../lib` 与 `@loader_path`（以前误用可执行
  程序的 `@executable_path`；两者只依赖系统库，修前也能加载）。Linux 包不变。C ABI 不变。
- Windows：`find_package(KuiC)` 后链接 `KuiC::C` / `KuiC::Cpp` / `KuiC::ExtensionAPI` / `KuiC::MediaAPI` 的 MSVC 目标自动带 `/utf-8`
  （与 C++ SDK 的 `Kui::Kui` 相同）。包里的头带 UTF-8 中文注释，以前中文 Windows 上不加 `/utf-8` 的 Wrapper 使用方编不过
  （注释吞掉下一行声明）。C ABI 不变。
- Linux：窗口句柄还没释放就调 `kui_platform_shutdown()`，之后再 `kui_window_release` 不再段错误（X 连接留到最后一个窗口释放
  才关闭）。C ABI 不变。
- Linux：页面上有过渡 / 关键帧动画时主线程不再空转（以前帧尾续帧排 0 ms 定时器，CPU 占满一个核），帧按约 16 ms 的动画帧
  节拍出。C ABI 不变。
- macOS：有动画时不再重复出帧，画面不变的帧（如 `steps()` 动画两次跳变之间）与 CPU 光栅路径不再空转；动画帧按窗口所在屏幕的
  刷新率出（120 Hz 屏 8 ms 一帧）。C ABI 不变。
- 页面里 `<select>` / `<input list>` 的原生下拉、`kui_document_show_context_menu` 在 NativeWindow 弹窗模式下的菜单不再被屏幕
  截断：下拉在下方放不下时翻到控件上方并限制高度，菜单放不下时翻到指针另一侧。C ABI 不变。
- `kui_window_minimize` 之后紧接 `kui_window_restore` / `kui_window_maximize`：macOS 上以前还原不生效（动画结束窗口照样
  最小化）、最大化被丢掉，`kui_window_is_minimized` 要过半秒才为 1；内核修复后与 Windows 一致。
- `kui_document_get_extension_state` 的 `watching`：Linux / macOS 上 `kui_document_watch_extensions` 之后以前读到 1 还是 0
  看时机；这两个平台还没有目录监视，现在如实为 0。
- `kui_window_on_resize`：Linux / macOS 上以前从不调用（内核只存回调不调；程序主动改尺寸时连 `resize` 事件也漏掉）；
  内核修复后与 Windows 一致。
- `kui_platform_post_to_main_thread`：macOS 上 `kui_platform_shutdown` 时还在排队的回调以前不在 shutdown 内部调
  `discard_fn`（内核把回调直接交给 GCD）；内核修复后与 Windows / Linux 一致。
- `kui_platform_get_monitor_from_window`：macOS 上传入 `kui_window_get_native_handle` 的结果以前返回 `KUI_ERR_INTERNAL`
  （内核把内容视图当窗口用）；说明同步改为「macOS 上是内容视图 `NSView*`」。
- `kui_script_engine_register_function` 的 C 函数返回错误时，macOS 上 Lua 拿到的错误文本以前是 `caught (...) exception`
  （内核 libkui 带了 Skia 的私有标准异常 typeinfo）；修复后与其它平台一致。
- `kui_window_save_screenshot` 写出的 PNG 不是页面画面（内核 `Renderer::saveScreenshot` 对已上屏的 GL 表面做快照）；
  内核修复后先画一帧再读回，头注释同步说明。
- `kui_element_append_child` 以前不检查把祖先（或元素自己）追加到自己子树下的情况，
  原生 `appendChild` 也不检查，结果是 DOM 变成环；现在返回 `KUI_ERR_INVALID_ARG`。

### Added

- `kui_event_get_related_target`：鼠标事件（mouseover / mouseout / mouseenter / mouseleave）与焦点事件（focus / blur）的
  `relatedTarget`，`<kui-context-menu>` 的 `menu-open` 里是被右键的元素；没有时 `KUI_ERR_NOT_FOUND`。
- `kui_document_set_default_context_menu_enabled` / `kui_document_get_default_context_menu_enabled`：引擎自带的默认右键
  菜单（剪切 / 复制 / 粘贴 / 全选）3.61.8 起默认不显示，用它对整个文档开启（`kui_document_load_html` 换页后保持）；页面也可以
  写 `<html context-menu>`。`contextmenu` 事件与 `kui_document_show_context_menu` 弹的菜单不受影响。
- Linux x64 / macOS arm64 正式包（Release），与 Windows 包同一冻结清单、同一组示例与验收口径；`find_package(KuiC)` 在这两个
  平台导入 `lib/libkui_c.so|.dylib`，`kui_c_copy_runtime_dlls()` 只把 `bin/` 里按目录加载的插件放到目标旁边。
- `kui_platform_post_to_main_thread(fn, discard_fn, user_data)`：本头文件里唯一可以从任何线程
  调用的函数，把回调交给主线程，在事件循环里异步执行（同一线程投递的按顺序）。平台未初始化或
  已开始关闭时返回 `KUI_ERR_NOT_SUPPORTED`；关闭时还在排队的任务不执行，改调可选的
  `discard_fn`（在关闭线程上），供外部运行时释放状态。
- `kui_http_client_fetch_async_on_main_thread`：与 `kui_http_client_fetch_async` 相同的请求，
  但回调在主线程执行，可以直接操作 DOM。`kui_http_client_fetch_async` 的回调一直在 HTTP 工作
  线程上执行，头文件现在写明了这一点。
- 常用窗口、DOM 与平台操作 32 个（C 头第 9 节）：`kui_window_focus` / `has_focus`、
  `set_cursor`（`KuiCCursor`）/ `set_cursor_visible`、`set_fullscreen` / `is_fullscreen`、
  `set_frameless` / `set_frameless_shadow` / `get_frame_state`、`set_frame_radii` /
  `get_frame_radii`、`set_ime_candidate_pos`；`kui_element_insert_before`、`replace_child`、
  `clone`、`matches`、`closest`、`get_outer_html`、`insert_adjacent_html`、`append_text`、
  `has_focus`、指针捕获三个；`kui_document_element_from_point`、
  `get_elements_by_class_name` / `get_elements_by_tag_name`；`kui_platform_message_box`、
  `open_url`、`now`、`get_monitor_from_point` / `get_monitor_from_window`。窗口关闭 / 聚焦
  通知继续用窗口事件 `close`、`focus`、`blur`。
- 桌面集成 25 个（C 头第 10 节）：`kui_window_set_menu_bar` / `clear_menu_bar` /
  `menu_set_checked` / `menu_set_enabled`（菜单以 POD 结构描述，每项带调用方 id，激活时回调
  该 id；C 层保存定义副本，改勾选 / 禁用时重建原生菜单，不依赖原生内部命令 id）；托盘
  `kui_window_tray_*` 13 个（创建 / 销毁 / 显隐 / 提示 / 图标 / 右键菜单 / 弹出菜单 / 气泡 /
  四种点击事件回调 / 模拟事件）；`kui_window_bind_shortcut` / `unbind_shortcut` /
  `unbind_all_shortcuts` / `set_shortcuts_enabled`；`kui_document_show_toast` /
  `dismiss_toast` / `dismiss_all_toasts` / `get_toast_count`；`kui_window_save_screenshot`。
- 应用框架 40 个（C 头第 11 节）：路由 18 个（`kui_document_router_*`：增删 / 清空 / 查询路由，
  `register_view` / `unregister_view` 登记显示视图的容器，`push` / `replace` / `go`，取当前路由
  （回调一次给出路径、模式、`:name` 参数与查询参数）/ 当前路径 / 参数 / 历史，全局进入 / 离开守卫，
  导航完成回调）；数据绑定 11 个（`KuiObservable` 字符串值：`create` / `retain` / `release` / `set` /
  `get` / `subscribe` / `unsubscribe` / `bind`（单向或双向，绑定时立即写入）/ `unbind` /
  `unbind_all`，以及 `kui_document_flush_bindings`）；动画状态 2 个（`kui_element_get_animation_state`、
  `kui_document_get_animation_counts`）；Observer 9 个（`KuiObserver`：Mutation / Resize /
  Intersection 三种创建函数、`kui_mutation_observer_observe`、`kui_observer_observe` /
  `unobserve` / `disconnect` / `retain` / `release`）。带回调的函数都接受 `release_fn`，KUI 在不再
  引用 `user_data` 时调用它一次；回调里释放 Observable / Observer 的最后一个引用是安全的。
- `kui_element_get_computed_style_value`：按 CSS 属性名读取计算后的值（等于
  `getComputedStyle(el).getPropertyValue(name)`，与 Lua 同口径，逻辑属性按 `direction` 映射）。
- 弹出层 / 选择器 / 音频 37 个（C 头第 12 节）：提示框与右键菜单（`kui_document_show_tooltip` /
  `show_context_menu`（复用第 10 节的 `KuiCMenuItem`，带 `release_fn`）/ `dismiss_popup` /
  `dismiss_all_popups` / `dismiss_popups_of_type` / `has_popups` / `has_popup_of_type` /
  提示延迟与配色（颜色为 `0xRRGGBBAA`）/ `set_popup_mode`）；`<input>` 选择器
  （`kui_element_open_input_picker` 与 `kui_document_close` / `commit` / `get_input_picker_state` /
  `get_input_picker_target` / `set_input_picker_enabled` / `month` / `color_hsv` / `time`）；游戏音频
  （`kui_document_audio_*` 16 个：可用性、播放、停止、暂停、音量 / 声像 / 音高、跳转、状态、分组音量与
  静音、全部停止 / 暂停、预加载 / 卸载、计数）。
- 媒体与 Lottie 播放控制 9 个（C 头第 13 节）：`kui_media_load` / `set_loop` / `set_autoplay` /
  `get_playback_flags`（loop / autoplay / ended），`kui_lottie_stop` / `seek` / `set_speed` / `set_loop` /
  `get_state`（`KuiCLottieState`：播放、循环、自动播放、速度、0-1 位置、加载状态）。
- 扩展与 DevTools 生命周期 8 个（C 头第 14 节）：`kui_document_load_extension` / `unload_extension` /
  `reload_extension` / `unload_all_extensions` / `watch_extensions`（目录热重载，NULL 停止）/
  `get_extension_state`，`kui_window_stop_devtools` / `get_devtools_state`（运行、端口、连接数；访问 token
  在已有的 `kui_window_get_devtools_url` 里）。
- 拖放数据 9 个（C 头第 15 节）：`kui_event_drag_set_data` / `get_data`（未设置为 `KUI_ERR_NOT_FOUND`）/
  `clear_data`（format 为 NULL 清全部）/ `get_type_count` / `get_type`，`set_drop_effect` / `get_drop_effect`
  （`KuiCDropEffect`）、`set_effect_allowed` / `get_effect_allowed`（`KuiCEffectAllowed`）；不是拖放事件时
  `KUI_ERR_NOT_SUPPORTED`。
- 脚本引擎控制 15 个（C 头第 16 节，值类型 `KuiCScriptValue`，函数句柄 `KuiScriptFunction`）：
  `kui_script_engine_eval_value` / `eval_file` / `call_function` / `get_last_error`（完整错误文本）/
  `register_function` / `set_global` / `get_global` / `set_print_handler` / `set_memory_limit` /
  `set_instruction_limit` / `get_resource_usage`，`kui_script_function_create` / `call` / `retain` / `release`。
  C 函数返回非 `KUI_OK` 时在 Lua 里抛出错误；回调里释放引擎会推迟到回调返回之后。
- 自定义元素自绘、tick 与输入 22 个（C 头第 17 节）：`kui_document_define_custom_element_ex`
  （`KuiCCustomElementDefinition`：生命周期回调之外加 paint / tick / needs_tick / key / mouse / wheel / ime，
  共用一个 user_data 与 release_fn）；绘制 `kui_paint_get_info` / `fill_rect` / `fill_rounded_rect` /
  `stroke_rect` / `stroke_rounded_rect` / `draw_text` / `draw_pixels` / `draw_image` / `draw_decoration_line` /
  `save` / `restore` / `translate` / `scale` / `rotate` / `set_opacity` / `clip_rect` / `clip_rounded_rect`；
  `kui_element_measure_text` / `request_repaint` / `invalidate_rect`；`kui_devtools_dispatch_ime_event`。
  原生的固有尺寸回调布局从不读取，未开放（`T-DEBT-CUSTOM-ELEMENT-INTRINSIC-SIZE-UNUSED`）。
- 组件 65 个（C 头第 18 节，新源文件 `src/kui_c_components.cpp`）：`kui_document_register_builtin_components`；
  `kui_theme_manager_*` 9 个（创建、释放、注册、应用、当前主题、主题名、变量）；`kui_virtual_list_*` 14 个
  （`KuiCVirtualListConfig`：渲染 / 逐行高度 / 焦点 / 激活回调，键盘导航；状态、增删行、滚动、焦点）；
  `kui_list_view_*` 16 个（`KuiCListViewConfig` 的行数据回调与配色，选择、滚动、状态）；`kui_tree_view_*` 25 个
  （节点增改查、展开收起、单选 / 多选、滚动）。组件在自己的回调里释放时推迟到回调返回之后。
- 文档样式配置 2 个（C 头第 19 节）：`kui_document_set_style_profile` / `get_style_profile`（`KuiCStyleProfile`）。
- 冻结清单从 195 个导出追加到 462 个；原有 195 个函数的签名摘要逐字节不变。

### Added

- `KuiCConfig.cmake` 新增 `KuiC_USE_DEBUG_VARIANT`（默认 `ON`，与 C++ SDK 的 `Kui_USE_DEBUG_VARIANT` 同义）：
  设为 `OFF` 时 Debug 配置也链接并部署 Release 版 `kui_c.dll` / `kui.dll`；选中结果在
  `KuiC_DEBUG_VARIANT_SELECTED`。以前 Debug 路径写死为 `bin/debug`、`lib/debug`。
- 包根新增 `THIRD_PARTY_NOTICES.md`、`BUILD_INFO.txt`、覆盖全部文件的 `SHA256SUMS.txt` 和
  `verify_package.py`（在包根运行即可自查包是否完整、`bin/kui.dll` 自报的构建身份是否一致）。
- 包内随带 DevTools MCP（`tools/devtools_mcp`）和与宿主语言无关的文档（`docs/`，与 C++ 包同名文件相同）。

### Fixed

- 包内 `cmake/KuiCConfig.cmake` 由打包脚本按系统代码页读写模板，中文注释被弄坏并吞掉换行，
  `get_target_property(... RUNTIME_OUTPUT_DIRECTORY)` 一行并进了注释（3.61.7 实测）：自带
  `RUNTIME_OUTPUT_DIRECTORY` 的目标因此拿不到逐目标的运行库拷贝。现按 UTF-8 原样生成，并由包级验证逐字节核对。
- 包内不再带上一次发版同步回仓库的 `sdk/c/bin` 里已删除的旧文件，也不再带 `cmake/*.cmake.in` 生成模板。

### 包结构（2026-11-20 补出，版本号不变）

- 源码 C++ Wrapper 从本包拆出，单独成包 `kui-cpp-wrapper-sdk-3.61.8-<平台>.zip`（C++ 的默认推荐，带与本包逐字节相同的运行库）。
  本包只留纯 C：`cpp_wrapper/`、`bin/kui_cpp_*` 与 `kui_cpp_demo` 不再随本包；`PREBUILT_ARTIFACTS.json` 去掉
  `cpp_wrapper_examples` / `wrapper_demo`。`KuiCConfig.cmake` 只在包里有 `cpp_wrapper/` 时定义 `KuiC::Cpp`（新变量
  `KuiC_CPP_WRAPPER_FOUND`），本包里链接 `KuiC::Cpp` 会在配置期报「找不到目标」。C ABI 不变。


---

## [3.61.7] - 2026-11-07

补记：下面是 3.1.0 之后、直至 3.61.7 随产品版本发布的 C ABI 变更。它们发布时一直挂在
`[Unreleased]` 下（本文件当时不在发版提升 CHANGELOG 的清单里），3.61.7 的 C 包里带的正是这一段。

### Added

- `kui_media_audio` is now a real C11 implementation, not merely a C ABI
  exported by C++ code. Its standalone project consumes `KuiC::MediaAPI` and
  retains the exact 26-symbol DLL export surface. The archive carries its source,
  pinned miniaudio header/license and a DLL rebuilt from the final staging tree;
  extracted-package verification rebuilds it again. Editor, PDF and Video keep
  their C++ implementations but can now obtain their protocol headers from
  `KuiC::ExtensionAPI` / `KuiC::MediaAPI`; 3D remains native-SDK-only.
- Formal Windows C SDK archives now include Release binaries built from the
  final staging tree itself: 11 C examples, 189 C++ Wrapper examples, the
  Wrapper demo, pure-C hello extension and pure-C audio plugin. `PREBUILT_ARTIFACTS.json` freezes
  the exact versioned inventory, while extracted-package verification executes
  shipped binaries and rebuilds the sources independently.
- Added `KuiC::ExtensionAPI` and `KuiC::MediaAPI` authoring targets plus the
  canonical protocol headers. The packaged `extensions/hello` example rebuilds
  without linking either `kui.dll` or `kui_c.dll`.
- Added 11 independently buildable pure-C Full Profile examples covering DOM,
  Window, Lua, HTTP, platform services, custom elements, media/Lottie,
  extensions/3D, Canvas/WebGL, PDF and DevTools.
- The Windows C SDK ZIP now carries the complete 189-source Wrapper example
  snapshot and its runtime assets. Extracted-package verification builds all C
  examples in Release/Debug, runs six deterministic examples and builds all 189
  Wrapper targets; a repository-only source reference is no longer sufficient.
- C packaging now pairs `kui_c.dll` with the exact `kui.dll` deployed by the
  same C ABI build configuration instead of taking the core runtime from an
  independently changing native build directory.
- Promoted the Windows x64 package from Core Profile to Full Profile: networking,
  Lua, extension/media, Canvas/WebGL, custom elements, PDF, platform services and
  the standalone 3D protocol are now available through a stable pure-C surface.
- Expanded and froze the product-major-3 ABI from 120 to 195 exports. Header,
  implementation, manifest, normalized signature digest, PE exports, POD layouts
  and enum values are checked together.
- Migrated the remaining 84 specialized native examples. The source C++ Wrapper
  now compiles all 189 native example sources and the release gate launches ten
  representative Full Profile GUI programs.
- Implemented the previously draft Document/Element surface: file loading,
  stylesheet management, `<head>`, selector lists, innerHTML, class helpers,
  element traversal and tree mutation.
- Added the Window/Platform bridge required by source-compatible consumers:
  size/position/state, resize callbacks, close, DevTools startup/URL, F12
  configuration and primary-monitor geometry.
- Implemented all four formerly declaration-only in-process DevTools automation
  functions (mouse/key dispatch, box model and raw command dispatch).
- Expanded the pure-C regression suite from 185 to 227 assertions.
- Frozen the original 120 Windows x64 Core Profile exports for product major 3.
  This historical baseline is now extended by the 195-export Full Profile gate. The gate
  compares the public header, implementations, manifest, normalized function
  signature SHA-256 and exact PE export table, and locks public POD sizes and enum values.
- Added the mandatory Windows package with Release/Debug `kui_c` and core
  binaries, import libraries, source C++ Wrapper, license/version metadata and
  relocatable `find_package(KuiC)` targets. Matching C PDBs enter the symbols package.
- Added extracted-package consumers covering MSVC and clang-cl, C and C++,
  Release and Debug, and `/MD`/`/MDd`/`/MTd` consumer CRTs.

### Changed

- `KUI_C_API_VERSION_*` now follows the repository root product version
  (`3.54.0` at this change) instead of maintaining an independent `3.1.x`
  maturity number. Version governance and the full-release version step keep the
  mirror synchronized.
- The source C++ facade now builds all 189 native example sources through the C
  ABI, including the 84 previously excluded specialized examples.
- Behavior change: `kui_element_get_offset_metrics` now returns whole pixels,
  like browsers (product decision, matching Chrome 153 measured on the same
  machine). `out_left` / `out_top` round the exact offset to the offset parent
  and `out_width` / `out_height` round the exact border-box size, each as
  floor(x + 0.5); a box that wraps across lines reports the bounding box of its
  line fragments. The out-parameters stay `float` and the 195-export surface is
  unchanged; the C++ Wrapper `Element::offset*()`, Go `OffsetMetrics()` and Rust
  `kui_sys` follow automatically. Use `kui_element_get_bounding_rect()` for
  sub-pixel geometry. See the root `CHANGELOG.md`
  (`T-DEBT-OFFSET-METRICS-ROUND-TO-INTEGER`).
- Behavior change: `kui_element_get_client_metrics` (all four values) and the
  `out_width` / `out_height` of `kui_element_get_scroll_metrics` now return whole
  pixels, like browsers (product decision, matching Chrome 153 measured on the
  same machine at DPR 1 / 1.25 / 1.5 / 2): each is floor(x + 0.5) of the exact
  padding box minus a rendered scrollbar, border width, or scrollable extent.
  A non-replaced inline box (`display:inline` `<span>` and the like) reports 0
  for all six values, as browsers do. The scroll offsets (`out_left` /
  `out_top` of `kui_element_get_scroll_metrics`) are not rounded, and scrolling
  itself is unchanged: the maximum scroll offset is still the exact one. The
  out-parameters stay `float` and the 195-export surface is unchanged; the C++
  Wrapper `Element::client*()` / `scrollWidth()` / `scrollHeight()`, Go
  `ClientMetrics()` / `ScrollMetrics()` and Rust `kui_sys` follow automatically.
  Use `kui_element_get_bounding_rect()` for sub-pixel geometry. See the root
  `CHANGELOG.md` (`T-DEBT-CLIENT-SCROLL-METRICS-ROUND-TO-INTEGER`).

### Fixed

- `kui_element_get_offset_metrics` now returns what its header comment always
  promised: `out_left` / `out_top` are the border-box offset relative to the
  offset parent's padding box (CSSOM View, matching Chrome 153), unaffected by
  scrolling and transforms (rounding: see the behavior change under Changed).
  Previously they were the content-box
  position in document coordinates. Signature and the 195-export surface are
  unchanged; the C++ Wrapper `Element::offsetLeft/Top()`, Go `OffsetMetrics()`
  and Rust `kui_sys` follow automatically. See the root `CHANGELOG.md`
  (`T-BUG-CSSOM-OFFSET-LEFT-TOP-PARENT`).

The GA claim is deliberately bounded to the Windows x64 Full Profile with MSVC
and clang-cl consumers. MinGW, Linux and macOS remain deferred.

---

## [3.1.0] - 2026-07-26 - First working implementation

Promotes the 3.1.0-preview design draft to an implemented API. The version now
matches `KUI_C_API_VERSION_*` in `include/kui_c.h`, which the preview tag did not.

### Added

- **Platform and Window — the M2 minimum-viable set is now complete.** A pure C
  program can open a window, load HTML, drive the DOM from a timer and exit
  cleanly; `examples/window_demo.c` does exactly that and is run as an end-to-end
  check (it quits itself from a timeout callback, so it runs unattended).
- **Three places where the draft did not match the library, found while
  implementing this:**
  - The draft declared a `KuiApplication` handle with create/release. **KUI has no
    Application class** — the corresponding surface is the all-static
    `kui::Platform`. Inventing a handle would have meant fabricating an object the
    library does not have, so that section is now handle-free `kui_platform_*`.
  - `kui_window_create` took a `KuiApplication*` that cannot exist.
  - `kui_window_set_document` was unimplementable: a window creates and owns its
    document. The API is `kui_window_get_document`, which yields a counted
    reference that outlives the window.
- **A third handle lifetime model, now documented alongside the other two.**
  Windows are uniquely owned (C++ hands back a `unique_ptr`), so there is no
  retain and `kui_window_release` **destroys** rather than decrements. Compare:
  Document/Element are reference counted; a `KuiEvent*` is borrowed for the
  duration of its callback.
- Measured behaviours written into the header rather than guessed: a created
  window is **already visible** (there is no hidden-until-show step), and
  `KuiWindowProps.no_resize` / `no_decorations` are phrased negatively because the
  library defaults are on and `Window` exposes no setter for either — a
  positively-named field would have made `memset(0)` mean "fixed size, no
  chrome", with no way back.
- **First working implementation — a vertical slice through the whole stack.** The
  header is no longer draft-only: `kui_c.dll` builds, exports the implemented
  functions, and is covered by tests written in C. Implemented so far:
  `kui_get_version`, `kui_status_message`, Document create/retain/release/
  load_html/root/body/get_element_by_id/query_selector/create_element, Element
  retain/release/get_tag_name/get_id/attributes (get/set/has/remove)/text_content
  (get/set), the whole Events category (listener add/remove/remove-all, synthetic
  dispatch, event type/target/currentTarget/flags, preventDefault,
  stopPropagation, mouse client/page/offset coordinates and button, keyboard
  key/code/modifiers), inline style (property get/set/remove, !important query,
  whole-declaration cssText read/write, property enumeration) and geometry
  (bounding rect plus client/offset/scroll metrics). Everything else in the header
  stays declared but unimplemented, and is now marked `[DRAFT]` per section so it
  is clear what links and what does not.
- `examples/hello_world.c` — the ROADMAP M2 exit criterion, in plain C, headless.
- Inline style values are returned **serialized**, which is not always the string
  that was set: `color: red` reads back as `#ff0000` (measured, and asserted in
  the tests so a change in serialization is caught). Documented in the header.
- The README's "Design Sketch" was replaced: its example used the draft API
  (`KuiApplication`, `kui_window_set_document`) and therefore could not compile —
  worse than having no example. It is now the real call sequence, matching
  `examples/window_demo.c`.
- `tests/test_kui_c_abi.c` — 185 assertions, written in C rather than C++ so that
  it also proves the header is C-clean and usable with no C++ runtime present.
  Covers NULL arguments, absent-vs-empty distinction, the two-call string
  pattern (length query / too-small buffer / exact fit), UTF-8 byte fidelity,
  retain/release balance, and that a handle stays valid after its element leaves
  the document.
- `CMakeLists.txt` — builds in tree against the `kui` target, or standalone
  against a packaged SDK via `find_package(Kui)`.

### Changed

- **`KuiMouseEventType`, `KuiMouseButton` and `KuiKeyEventType` renamed to
  `KuiCMouseEventType`, `KuiCMouseButton`, `KuiCKeyEventType`** (enumerators to
  `KUI_C_*`). The draft names collided with the extension ABI in
  `<kui/extension/kui_extension_api.h>` (v11, shipped, used by the editor/PDF/3D
  extensions) — with *different values for the same names*: button 0 is LEFT
  there and NONE here. Same name with different meaning is the one collision that
  must never ship, and the extension ABI cannot move.
- `KuiWindowProps.title_len` is now `size_t` with `0 = strlen`, matching every
  other string input in the header. It was `int` with `-1 = strlen`.
- Added `KUI_ERR_BUFFER_TOO_SMALL`, which the two-call output pattern requires
  and the draft never defined, despite referring to it in comments.
- Added the `KUI_C_API` export macro. Without it, nothing linked on Windows.
- Handle lifetime is now specified and implemented: handles are reference
  counted, every function returning a handle gives the caller a reference, and
  `kui_document_retain` / `kui_element_retain` / `kui_element_release` were added
  (the draft had no way to release an element at all).

---

## [3.1.0-preview] - 2026-05-23 - Design draft published

### Added

- Initial design draft for the KUI C ABI SDK:
  - `README.md` with status, motivation, design principles
  - `ROADMAP.md` with three-milestone implementation plan (M1 ABI freeze / M2 skeleton / M3 GA)
  - `include/kui_c.h` - C header draft showcasing the future API surface

### Notes

This is a **design preview**, not a working SDK. The header file is intended as a discussion artifact and reference for the implementation in a future minor release.

For working KUI in v3.1.0, use the C++ SDK at `../cpp/`.
