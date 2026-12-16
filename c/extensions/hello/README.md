# `kui_ext_hello` extension example

This is a pure-C extension using KUI's separate `kuiext_*` protocol. It does
not link `kui.dll` or `kui_c.dll`; the host passes all services through
`KuiExtHostAPI` function pointers.

In the repository the source is `examples/extension_hello/` and it is built as the `kui_ext_hello` target together
with the other examples (`python build.py kui_ext_hello`). The SDK packages ship the same source as `extensions/hello/`,
which is the path used below.

## What the extension does

`<kui-hello>` is one custom element with enough real behaviour for the nine `native/extension` examples
(hello, custom tag, attribute invalidation, DOM lifecycle, toolbar, notification, data table, chart, spectrum).
Everything is computed with integer arithmetic, so the same inputs give the same numbers on every platform.

| Area | What it shows |
|---|---|
| Painting (`onPaint`) | `mode` picks what is drawn: a colour banner (default), a bar chart (`mode="chart"`), a tick-driven LED spectrum (`mode="spectrum"`); `mode="data"` draws nothing and is only a handle for calling methods. |
| Lifecycle | `onConnected` / `onDisconnected` / `onAttributeChanged` are counted and logged in a ring of the last 24 events. |
| Ticking | `onTick` advances the spectrum one `speed` step per frame and asks for a repaint; `onNeedsTick` says when the element wants ticks at all (a paused spectrum lets the page sleep). |
| Sizing | `onIntrinsicSize` returns a default size per mode (banner 180 x 36, chart 320 x 160, spectrum 320 x 120). The engine asks it like it asks an `<img>`: an element that gets no CSS width / height is laid out at the size the extension reports (a block-level flex / grid item still stretches across, `width: 100%` and `display: block` work as usual), and a CSS width or height wins over the callback; `onPaint` draws into whatever content box the page gives it. |
| Typed methods | `greet`, `add`, `describe`, `upper`, `reverse`, `repeat`, `wordCount`, `toggle` (argument and result types, argument-count checks by the host), `getVersion`. |
| Lifecycle methods | `getStats`, `getElementStats`, `getEventCount`, `getEvent(index)`, `resetStats`, `getFrameCount`; `setFrame(frame)` assigns an element's chart / spectrum frame (the same effect as changing the `phase` attribute, but it also works when the attribute already has that value). |
| Data | `getRowCount`, `getRow(index)`, `getRevision`, `refreshData` (a small data set that changes with its revision); `getSeries(series, frame, count)` and `getSpectrum(frame, bands)` are the numbers behind the chart and the spectrum. |
| Notices | `postNotice(level, text)`, `noticeCount`, `takeNotice`: a FIFO queue of 16; elements with `notify="true"` also post a notice for their own connect / disconnect / attribute changes. |

Attributes (all optional): `mode`, `name`, `label`, `color` (`#rgb`, `#rrggbb`, or teal / blue / green / orange / red / purple / slate),
`size` (banner font size), `series` (0..3) and `bars` (3..16) for the chart, `bands` (4..24), `speed` (1..8), `peak` and `paused`
for the spectrum, `phase` (assigns the chart / spectrum frame), `labels`, `notify`. Boolean attributes use the values
`true` / `1` / `yes`: the host's `getAttribute` cannot tell a bare attribute from a missing one.

The plugin is tested by `tests/component/test_extension_hello.cpp` (`test_extension_hello`), which builds the same source as a
second DLL and checks every method, the lifecycle log, ticking and the rectangles `onPaint` emits against an independent model.

From an extracted C ABI / C++ Wrapper SDK:

```powershell
cmake -S extensions/hello -B build-hello-extension `
  -DKuiC_DIR="$PWD/cmake"
cmake --build build-hello-extension --config Release
```

From an extracted native C++ SDK, use `-DKui_DIR="$PWD/cmake"` instead. Formal
Windows packages already contain the resulting `bin/kui_ext_hello.dll`; the
command above proves extension authors can rebuild it from the shipped source.

The production 3D extension is different: its host-facing entry points are a C
ABI, but its implementation links `Kui::Kui` and uses native engine types, so
it requires the native C++ SDK plus Filament and Bullet rather than `KuiC`.
