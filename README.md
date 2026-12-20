# X-HiBer-Module-TextLib

面向 MCU 电子纸/点阵屏的轻量文本模块（C++17）：**位图字库 + UTF-8 解码 + TTY/ANSI 转义解析 + 字符栅格 + 双位平面流式渲染 + 可选轻量/真实 `std::ostream` 双后端**。

为 STM32F103C8T6（20KB SRAM / 64KB Flash）+ 400×300 三色 SSD1683 设计，也可独立用于任何实现 `BitmapSink` 的图形输出目标。

## 两种流后端与取舍（为什么默认不用 `std::ostream`）

- F103C8T6 只有 64KB Flash。实测加入 libstdc++ `std::ostream` 会拉入 `ostream-inst`/`wlocale`/`num_put<wchar_t>` 等，链接体积膨胀到约 191KB，超出 64KB。因此默认构建只包含轻量后端 **`LightTerminal`**：对象自身直接支持 `tty << "text" << 123`（由 `TextStream` 提供 `const char*`、`char`、各宽度十进制整数、`Write`/`Put`、`Failed`/`ClearError`），完全不依赖 `<iostream>` 和 libstdc++ iostream。`Terminal` 是 `LightTerminal` 的兼容别名。
- 需要标准流生态（`std::ostream&`、`std::hex`/`std::setw`/`std::flush` 等操纵符）且 Flash 充足的目标/主机，可包含可选头 `include/xh_textlib_std.hpp` 并使用 **`StdTerminal`**：它真实继承 `std::ostream`，内部无缓冲 `StdStreamBuf` 的 `overflow/xsputn` 直接调用 `TerminalCore::Feed()`，不写 stdout。该后端只在开启 CMake 选项 `XH_TEXTLIB_ENABLE_STD_STREAM=ON` 时编译链接，默认 `OFF`；GCC libstdc++ 的 nano/minimal 等精简配置属于工具链选择，本库不绑定。
- 400×300 三色双位平面是 30,000 字节，大于 F103C8T6 全部 20KB SRAM，无法整帧缓存。本库只保存字符栅格：默认内置 8×8 字体 + `line_gap=1px`（行距 9px）在 400×300 上为 **50 列 × 33 行 = 1650 单元**（最大容量仍为 1850 单元），每单元 32 位（21 位 Unicode + 前景/背景色 + 粗体/斜体/下划线/删除线），对象内栅格数组仍为 7,400 字节。渲染时 `Present()` 分两遍（Primary→Accent）逐行生成 50 字节行位图流式交给屏幕驱动，栈上仅需一行缓冲（上限 80 字节）。
- **行距**：`TerminalCore::Config::line_gap` 默认 `1` px，加在每行字形单元格之后；8×8 字体实际行距为 9px。下划线画在字形底行（y=7），下一行从 y=9 开始，中间 y=8 是背景色空白像素，解决首行下划线贴住/重叠第二行的问题。需要紧凑旧布局可显式设 `cfg.line_gap = 0`；自定义字体的行距 = `字形高度×scale + line_gap`，可用 `RowPitch()` 查询。

## 功能

- **字体**：内置公有领域 8×8 ASCII（0x20..0x7E，95 字形），支持 1..4 倍整数缩放（如 16×16 显示 ASCII）。`Font` 为轻量视图：可提供任意 `Glyph` 表（Unicode 码点、16 位行位图，左对齐 bit15），未知码点回退 `?`；不随库强制绑定中文字库，CJK 点阵由用户按 Flash 预算提供。
- **UTF-8**：逐字节状态机，支持 1~4 字节、跨 `Feed`/`<<` 分片；过长编码、代理项、超范围、非法/截断序列产生 U+FFFD（渲染为 `?` / 替代）。
- **TTY/ANSI**：控制字符、CSI 光标/擦除/SGR、私有模式光标显隐、保存恢复、OSC/DCS 静默丢弃。
- **颜色语义**：三色 `TextColor { Black, White, Accent }`；Accent 在红面板为红，黄面板为黄。
- **输出目标**：`BitmapSink` 接口（宽高、BeginLayer、WriteRow、EndLayer、Commit）。`X-HiBer-Driver-YMC400300_042EABMFGN_R` 直接实现它，硬件屏幕即文本流输出目标。
- **资源**：轻量后端无动态分配、无异常、无 RTTI；`LightTerminal` 约 7.5KB，建议 `static`/全局，勿放任务栈。`StdTerminal` 额外内嵌 `std::ostream` 状态，仅在开启选项时构建。

## 目录

```text
include/xh_textlib.hpp               公共接口：TerminalCore/TextStream/LightTerminal（无 HAL、无 iostream 依赖）
include/xh_textlib_std.hpp           可选真实 std::ostream 后端 StdTerminal（默认不参与固件链接）
src/xh_textlib.cpp                   解析/栅格/渲染 + 内置字模引用
src/xh_textlib_std.cpp               StdTerminal 实现（仅 XH_TEXTLIB_ENABLE_STD_STREAM=ON 时编译）
src/xh_font8x8.inc                   由公有领域 font8x8_basic 转换的 ASCII 字模
tests/test_textlib.cpp               主机假 BitmapSink 单元测试（轻量后端）
tests/test_textlib_std.cpp           主机 StdTerminal/std::ostream 后端测试（仅选项开启时构建）
THIRD-PARTY-NOTICES.md               字模来源与公有领域声明
```

## 集成

依赖 `X-HiBer-OS` 的 `xh_def.h`（仅状态码/基本类型，不调用 OS 调度）。

```cmake
add_subdirectory(submodules/X-HiBer-Module-TextLib)
target_link_libraries(app PRIVATE xhiber_textlib)
```

| 变量 | 默认 | 说明 |
| --- | --- | --- |
| `XH_TEXTLIB_LIB_TYPE` | `OBJECT` | `OBJECT` 或 `STATIC` |
| `XH_TEXTLIB_BUILD_TESTS` | `OFF` | 主机编译时编入并注册测试 |
| `XH_TEXTLIB_ENABLE_STD_STREAM` | `OFF` | 为 `ON` 时把 `src/xh_textlib_std.cpp` 编入库并构建 `test_textlib_std`，同时 PUBLIC 定义 `XH_TEXTLIB_ENABLE_STD_STREAM=1`；会引入 libstdc++ iostream |
| 宏 `XH_TEXT_MAX_CELLS` | `1850` | 编译期最大字符单元数（决定终端对象体积） |
| 宏 `XH_TEXT_MAX_ROW_BYTES` | `80` | 行位图上限（80 字节=640 像素；400px 只需 50） |

## 快速上手（硬件屏幕作输出目标）

```cpp
#include "xh_driver_ymc400300_042eabmfgn_r.hpp"
using namespace XH::TEXT::v1;

static XH::EPD::v1::Driver_YMC400300_042EABMFGN_R display(cfg); // 见面板库
static LightTerminal tty;                                      // 约 7.5KB，静态/全局

display.Init();
tty.Begin(&display);                 // 绑定输出目标，计算 50×33 栅格（默认行距 9px）并清屏

tty << "\x1b[2J\x1b[H"
    << "\x1b[4mX-HiBer E-Paper\x1b[0m\r\n"
    << "Black text \x1b[31mRED\x1b[0m\r\n"
    << "uint32=" << 4294967295u << "\r\n";

// Present(false)：仅写屏幕 RAM；Present(true)：写完后触发全刷
tty.Present(true);
```

`LightTerminal` 对象自身就是轻量同步流（`TerminalCore` + `TextStream`），支持 `const char*`、`char`、`int/unsigned/long/unsigned long/long long/unsigned long long`（十进制），以及 `Write(const uint8_t*,len)` / `Write(const char*,len)`、`Put(char)` 直接喂原始 UTF-8/TTY 字节。写失败置 `Failed()`，不抛异常；`ClearError()` 复位。未 `Begin()` 时写入会失败但不改终端状态。`'\n'` 只换行不回车（TTY 惯例），需要回到行首请用 `"\r\n"` 或 `\r`。

### 直接 Feed（无 TextStream）

```cpp
const uint8_t bytes[] = "\x1b[2J\x1b[Hhello\r\n";
tty.Feed(bytes, sizeof(bytes) - 1u);
tty.Present(true);
```

### 可选真实 `std::ostream` 后端（`StdTerminal`）

默认构建不包含该后端。在 CMake 中开启 `-DXH_TEXTLIB_ENABLE_STD_STREAM=ON`（库会加入 `src/xh_textlib_std.cpp`，并 PUBLIC 定义 `XH_TEXTLIB_ENABLE_STD_STREAM=1`），然后：

```cpp
#include "xh_textlib_std.hpp"
using namespace XH::TEXT::v1;

static StdTerminal tty;               // 真实 std::ostream；仅大 Flash/主机使用
tty.Begin(&display);
tty << "STD " << 42 << "\r\n";        // 对象自身可写
std::ostream &os = tty;               // 可传给接受 std::ostream& 的函数
os << std::hex << std::uppercase << 255 << std::dec << std::flush;
tty.Present(true);
```

`StdTerminal` 同时继承 `TerminalCore` 与 `std::ostream`，内部 `StdStreamBuf` 的 `overflow`/`xsputn` 直接调用 `TerminalCore::Feed()`，不缓冲、不写 stdout/stderr。错误语义沿用 `std::ostream`：未 `Begin()` 时写入使流置 `badbit`，`Failed()` 等价于 `fail()`；错误状态下的 `<<` 被忽略，调用 `ClearError()`（等价于 `clear()`）后恢复。该后端会拉入 libstdc++ iostream/locale，F103C8T6（64KB Flash）固件请保持选项 `OFF` 并只包含 `xh_textlib.hpp`。

## 字体与栅格

```cpp
static const uint16_t kGlyphRows[] = { /* height 行，每行 bit15=最左像素 */ };
static const Glyph kGlyphs[] = { {0x4E2Du, kGlyphRows} }; // 例：'中'
static const Font kMyFont(kGlyphs, 1, 16, 16, 1);         // 16×16 点阵

Terminal::Config cfg;
cfg.font = &kMyFont;        // 生命周期必须覆盖 Terminal；为 nullptr 用内置 8×8
cfg.foreground = TextColor::Black;
cfg.background = TextColor::White;
cfg.cursor_visible = false;
cfg.auto_wrap = true;
cfg.tab_width = 8;
static Terminal cjk(cfg);   // 400×300 / 16×16 -> 25×18 格
```

`Font` 支持字形宽高 1..16 像素、整数缩放 1..4；`cell_width = glyph_width*scale`；
行距 `row_pitch = glyph_height*scale + Config::line_gap`（默认 `line_gap=1`）。  
**字号**：`Font::Builtin8x8(scale)` 保留经典 8×8 像素字模的整数放大（1..4），适合小字/复古像素风；
大字号应使用 `Font::BuiltinMono(pixel_size)`，内置 **12 / 16 / 20 / 24 / 32px** 五档原生分辨率字模
（XH Mono，由 OFL Terminus Font 的 ASCII 子集派生）。每个字号独立设计，不是把小点阵等比放大，
因此大字号笔画清晰、无块状割裂。源字模宽度为 6/8/10/12/16px；为容纳最小笔画补偿并留出至少 1px 字间呼吸量，水平步进为 **9/9/12/14/17px**（仍然紧凑，匹配当前粗细）。粗体/斜体超出本格的少量墨迹在渲染第二遍叠加到下一格，不截断笔画。
`TerminalCore::SetFont(font)` 可在运行期切换字体并重算栅格（若已 `Begin` 会清屏），不增加对象内存。
400×300 下五档分别为：12px→44×23、16px→44×17、20px→33×14、24px→28×12、32px→23×9。
**字重与最小笔画**：12~24px 原生 Normal 的 1px 细线在电子纸上可能被吞，非粗体向右补 1px 成 2px 实心笔画；对应粗体向右补 2px 成 3px。32px 原生 Normal 本身 2px，粗体补 2px 成 4px（旧 3px 的约 133%）。
12px 还有**字形级密度检测**：统计含 `101` 窄间隙的行数，达到 4 行判为密集字（如 m 及部分符号），只允许从笔画右端保间隙增厚，避免黑块；稀疏字（如 X）整字统一增厚，笔画交叉处连续、左右一致，不产生逐行修补导致的白缝/白洞。

```cpp
const Font f1 = Font::Builtin8x8();   // 8×8，默认 50×33 格（line_gap=1px）
const Font f2 = Font::Builtin8x8(2);  // 16×16，25×18 格
```

未知码点例如未注册的中文 `U+4E2D` 会按 `?` 渲染，但仍保留原码点在栅格中，便于后续换字库或调试。

## `LightTerminal`（别名 `Terminal`）/ `TerminalCore` API

| 方法 | 说明 |
| --- | --- |
| `Begin(BitmapSink*)` | 绑定目标，计算 cols/rows；超出 `XH_TEXT_MAX_CELLS` 返回 `OUT_OF_RANGE`，目标过小 `SIZE_ERR` |
| `operator<<(...)` / `Write(...)` / `Put(char)` | 由 `TextStream` 提供，`LightTerminal` 对象自身直接可写；`TerminalCore` 不含流接口 |
| `Failed()` / `ClearError()` | 轻量流错误标志查询/清除 |
| `Feed(data,len)` | 原始字节写入/解析（需已 Begin），未绑定返回 `STATE_ERR` |
| `Present(refresh=true)` | 按 Primary、Accent 两层顺序流式渲染并 `Commit(refresh)`；失败保持 `Dirty()` |
| `Reset()` | RIS：清屏回原点、恢复默认色/属性、重置 UTF-8 与转义解析状态 |
| `ClearScreen()` | 以当前背景色清屏并回原点 |
| `Columns()/Rows()/CursorColumn()/CursorRow()` | 栅格/光标查询（0 基） |
| `Foreground()/Background()/CursorVisible()/Dirty()/ClearDirty()` | 当前属性与脏标志 |
| `CodepointAt/CellForeground/CellBackground` | 只读栅格查询（调试/测试） |

### `BitmapSink` 渲染契约

`Present()` 严格调用：

1. `BeginLayer(Primary)` → `WriteRow(y=0..Height-1, bits, (Width+7)/8)` → `EndLayer(Primary)`
2. `BeginLayer(Accent)` → `WriteRow(y=0..Height-1, bits, (Width+7)/8)` → `EndLayer(Accent)`
3. `Commit(refresh)`

行位图 MSB 为最左像素，末尾补 0；`Primary` bit=1 表示黑墨，`Accent` bit=1 表示红/黄墨，白=两层皆 0。任意 `WriteRow/EndLayer/Commit` 失败立即停止并尽力 `EndLayer` 收尾，`Dirty()` 保持为真以便重试。硬件实现可在 `WriteRow` 里直接写屏 RAM，不必保存整帧。

## 支持的 TTY/ANSI 转义

| 类别 | 序列 | 行为 |
| --- | --- | --- |
| C0 | `BS 0x08`、`HT 0x09`、`LF 0x0A`、`VT/FF`、`CR 0x0D`、`BEL` | 退格、制表（按 `tab_width`，止于末列）、换行（底行滚屏）、忽略 |
| 光标移动 | `CSI A/B/C/D`（上/下/右/左）、`E/F`（下/上一行并回列 0） | 参数缺省 1，按屏范围截断 |
| 绝对定位 | `CSI H` / `f`（行;列）、`G` / `` ` ``（列）、`d`（行） | 1 基，缺省 1，截断/0 视为 1 |
| 擦除 | `CSI J`（0 光标至末尾 / 1 开头至光标 / 2 或 3 全屏） | 用当前背景色空格填充，不移动光标 |
| | `CSI K`（0/1/2）、`CSI X`（删 n 个字符） | 行擦除/字符擦除 |
| SGR | `0` 复位、`1/22` 粗体、`3/23` 斜体、`4/24` 下划线、`7/27` 反显、`9/29` 删除线 | 可组合；粗体向右扩一像素；斜体为单元格内像素错切；删除线横贯字形中部，下划线在底行，行间 gap 保持空白 |
| 颜色 | `30-37/39`、`90-97`、`40-47/49`、`100-107`、`38;5;n`/`48;5;n`、`38;2;r;g;b`/`48;2;r;g;b` | 映射到黑/白/Accent 三色（见下表） |
| 光标显隐 | `CSI ?25h` / `CSI ?25l` | 设置 `CursorVisible`，绘制为光标单元底行下划线 |
| 保存/恢复 | `CSI s`/`CSI u`、`ESC 7`/`ESC 8` | 保存/恢复行列；滚屏时保存行同步调整（限界内） |
| 其他 | `ESC D`（Index）、`ESC E`（下一行）、`ESC M`（反 Index）、`ESC c`（复位） | 支持 |
| 忽略 | `CSI ?...h/l` 除 25、`ESC (X` 等字符集、`OSC ... BEL/ST`、DCS/SOS/PM/APC、其他未知 CSI | 静默丢弃，不输出乱码 |

三色 ANSI 映射（非 16 色模拟）：

| ANSI 基本色 | 映射 |
| --- | --- |
| 黑（30/40）、绿（32/42）、蓝（34/44）、青（36/46） | `Black` |
| 红（31/41）、黄（33/43）、品红（35/45） | `Accent`（红/黄由屏决定） |
| 白（37/47） | `White` |
| 亮色 90-97 / 100-107 | 同色相基本色；未知直接色按 RGB 亮度/主色近似 |

256 色/RGB 只近似到三色；这是三色面板的固有限制，不承诺真彩色。

## 受限与注意

- 所有字形按固定宽度单元处理，不实现全角双宽、组合字符、双向文字、字距调整。
- 未实现滚动区域（DECSTBM）、插入/删除行、标签、鼠标上报、`38;2` 真彩未做精确色彩管理（按三色语义映射）。
- 非线程安全：多个任务共享同一终端对象时在应用层加互斥锁（X-HiBer-OS 的 Mutex）。
- 可选 `xh_textlib_std.hpp`（`StdTerminal`）会把 libstdc++ iostream/locale 带入链接，仅建议在开启选项且 Flash 充足的目标或主机端使用；F103C8T6 64KB 固件不要包含/开启。

## 测试

`tests/test_textlib.cpp` 使用假 `BitmapSink` 覆盖：内置 8×8 与 12/16/20/24/32px 原生字库/自定义字形与回退、`Begin` 尺寸上限、`Present` 两遍层顺序与错误收尾、颜色/背景/反显/粗体/斜体/下划线/删除线像素与行间 gap、各字号栅格重算、CR/LF/BS/TAB、自动换行与延迟换行、滚屏/反向滚屏、`CSI J/K/X/H/A/B/C/D/E/F/G/d/s/u`、SGR 基本与 256/RGB、OSC/字符集忽略、UTF-8 合法/分片/非法/过代理/过长、光标显隐、`TextStream` 十进制整数与失败状态，以及 `LightTerminal` 对象自身直接 `<<`/`Write`/`Put`/`Failed`/`ClearError`。

`tests/test_textlib_std.cpp` 仅在开启 `XH_TEXTLIB_ENABLE_STD_STREAM` 时构建，验证 `StdTerminal` 是真实 `std::ostream`、对象自身可 `<<` 且可绑定 `std::ostream&`、支持 `std::hex`/`std::setw`/`std::flush` 等标准操纵符、颜色/UTF-8/`Present` 渲染，以及 `badbit`/`Failed`/`ClearError` 语义；终端内容只进入栅格与 `BitmapSink`，不写 stdout。

```bash
# 默认轻量后端（只链接 xh_textlib.cpp，不引入 std 后端源/iostream 符号）
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror ^
  -I../X-HiBer-OS/Interface/include -Iinclude ^
  -DXH_TEXTLIB_VERSION_STRING=\"0.3.0\" ^
  src/xh_textlib.cpp tests/test_textlib.cpp -o test_textlib.exe
./test_textlib.exe   # test_textlib: ALL PASS

# 可选真实 std::ostream 后端
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror ^
  -I../X-HiBer-OS/Interface/include -Iinclude ^
  -DXH_TEXTLIB_VERSION_STRING=\"0.3.0\" -DXH_TEXTLIB_ENABLE_STD_STREAM=1 ^
  src/xh_textlib.cpp src/xh_textlib_std.cpp tests/test_textlib_std.cpp -o test_textlib_std.exe
./test_textlib_std.exe   # test_textlib_std: ALL PASS
```

已安装 CMake 时也可用 `cmake -B build -DXH_TEXTLIB_BUILD_TESTS=ON -DXH_TEXTLIB_ENABLE_STD_STREAM=ON` 构建并用 `ctest --test-dir build --output-on-failure` 运行（默认选项为 `OFF`，此时只构建 `test_textlib`）。

## 第三方组件

内置 8×8 ASCII 字模来自 Daniel Hepper 的 `font8x8_basic`（Public Domain，基于 IBM/Marcel Sondaar 公有领域 VGA 字体），不属于 OIHS 管辖，仅转换为统一的 uint16 行格式。详见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)。

## 许可证

本项目采用 **OH IT'S HiBer'S SHIT 有限开源许可证（OIHS）版本 1.3**（OIHS 仓库：https://github.com/HiBer2007/OIHS）。非商业使用按 OIHS 授予的有限权利进行；商业使用、再分发及其他未明确授予的权利须取得书面 OIHS-UAL。贡献受 OIHS-CLA 管辖。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.3
