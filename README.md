# X-HiBer-Module-TextLib

面向 MCU 电子纸/点阵屏的轻量文本模块（C++17）：**位图字库 + UTF-8 解码 + TTY/ANSI 转义解析 + 字符栅格 + 双位平面流式渲染 + 轻量文本流**。

为 STM32F103C8T6（20KB SRAM / 64KB Flash）+ 400×300 三色 SSD1683 设计，也可独立用于任何实现 `BitmapSink` 的图形输出目标。

## 为什么不用 `std::ostream` / 整屏帧缓冲

- F103C8T6 只有 64KB Flash。实测加入 libstdc++ `std::ostream` 会拉入 `ostream-inst`/`wlocale`/`num_put<wchar_t>` 等，链接体积膨胀到约 191KB，超出 64KB。因此本库提供自定义轻量 **`TextStream`**（`out() << "text"`、字符、十进制整数），默认构建完全不依赖 `<iostream>`；Flash 更大的目标可用可选适配头 `include/xh_textlib_std_ostream.hpp` 包成 `std::ostream`。
- 400×300 三色双位平面是 30,000 字节，大于 F103C8T6 全部 20KB SRAM，无法整帧缓存。本库只保存字符栅格：默认内置 8×8 字体在 400×300 上为 **50 列 × 37 行 = 1850 单元**，每单元 32 位（21 位 Unicode + 前景/背景色 + 粗体/下划线）共 **7,400 字节**。渲染时 `Present()` 分两遍（Primary→Accent）逐行生成 50 字节行位图流式交给屏幕驱动，栈上仅需一行缓冲（上限 80 字节）。

## 功能

- **字体**：内置公有领域 8×8 ASCII（0x20..0x7E，95 字形），支持 1..4 倍整数缩放（如 16×16 显示 ASCII）。`Font` 为轻量视图：可提供任意 `Glyph` 表（Unicode 码点、16 位行位图，左对齐 bit15），未知码点回退 `?`；不随库强制绑定中文字库，CJK 点阵由用户按 Flash 预算提供。
- **UTF-8**：逐字节状态机，支持 1~4 字节、跨 `Feed`/`<<` 分片；过长编码、代理项、超范围、非法/截断序列产生 U+FFFD（渲染为 `?` / 替代）。
- **TTY/ANSI**：控制字符、CSI 光标/擦除/SGR、私有模式光标显隐、保存恢复、OSC/DCS 静默丢弃。
- **颜色语义**：三色 `TextColor { Black, White, Accent }`；Accent 在红面板为红，黄面板为黄。
- **输出目标**：`BitmapSink` 接口（宽高、BeginLayer、WriteRow、EndLayer、Commit）。`X-HiBer-Driver-YMC400300_042EABMFGN_R` 直接实现它，硬件屏幕即文本流输出目标。
- **资源**：无动态分配、无异常、无 RTTI；`Terminal` 约 7.5KB，建议 `static`/全局，勿放任务栈。

## 目录

```text
include/xh_textlib.hpp               公共接口（无 HAL、无 iostream 依赖）
include/xh_textlib_std_ostream.hpp   可选 std::ostream 适配（默认不参与固件链接）
src/xh_textlib.cpp                   解析/栅格/渲染 + 内置字模引用
src/xh_font8x8.inc                   由公有领域 font8x8_basic 转换的 ASCII 字模
tests/test_textlib.cpp               主机假 BitmapSink 单元测试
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
| 宏 `XH_TEXT_MAX_CELLS` | `1850` | 编译期最大字符单元数（决定 Terminal 体积） |
| 宏 `XH_TEXT_MAX_ROW_BYTES` | `80` | 行位图上限（80 字节=640 像素；400px 只需 50） |

## 快速上手（硬件屏幕作输出目标）

```cpp
#include "xh_driver_ymc400300_042eabmfgn_r.hpp"
using namespace XH::TEXT::v1;

static XH::EPD::v1::Driver_YMC400300_042EABMFGN_R display(cfg); // 见面板库
static Terminal tty;                                           // 约 7.5KB，静态/全局

display.Init();
tty.Begin(&display);                 // 绑定输出目标，计算 50×37 栅格并清屏

tty.out() << "\x1b[2J\x1b[H"
          << "\x1b[4mX-HiBer E-Paper\x1b[0m\r\n"
          << "Black text \x1b[31mRED\x1b[0m\r\n"
          << "uint32=" << 4294967295u << "\r\n";

// Present(false)：仅写屏幕 RAM；Present(true)：写完后触发全刷
tty.Present(true);
```

`out()` 是轻量同步流，支持 `const char*`、`char`、`int/unsigned/long/unsigned long/long long/unsigned long long`（十进制），以及 `Write(const uint8_t*,len)` 直接喂原始 UTF-8/TTY 字节。写失败置 `out().Failed()`，不抛异常；`ClearError()` 复位。未 `Begin()` 时写入会失败但不改状态。`'\n'` 只换行不回车（TTY 惯例），需要回到行首请用 `"\r\n"` 或 `\r`。

### 直接 Feed（无 TextStream）

```cpp
const uint8_t bytes[] = "\x1b[2J\x1b[Hhello\r\n";
tty.Feed(bytes, sizeof(bytes) - 1u);
tty.Present(true);
```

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

`Font` 支持字形宽高 1..16 像素、整数缩放 1..4；`cell_width = glyph_width*scale`。

```cpp
const Font f1 = Font::Builtin8x8();   // 8×8，50×37 格（1850 字节上限内）
const Font f2 = Font::Builtin8x8(2);  // 16×16，25×18 格
```

未知码点例如未注册的中文 `U+4E2D` 会按 `?` 渲染，但仍保留原码点在栅格中，便于后续换字库或调试。

## `Terminal` API

| 方法 | 说明 |
| --- | --- |
| `Begin(BitmapSink*)` | 绑定目标，计算 cols/rows；超出 `XH_TEXT_MAX_CELLS` 返回 `OUT_OF_RANGE`，目标过小 `SIZE_ERR` |
| `out()` | 轻量 `TextStream&` |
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
| SGR | `0` 复位、`1/22` 粗体、`4/24` 下划线、`7/27` 反显 | 反显在写单元时交换前景/背景；粗体将字形向右加粗一像素 |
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
- 未实现滚动区域（DECSTBM）、插入/删除行、标签、鼠标上报、真彩 SGR（`38;2` 会尽力映射）。
- 非线程安全：多个任务共享同一 `Terminal` 时在应用层加互斥锁（X-HiBer-OS 的 Mutex）。
- 可选 `xh_textlib_std_ostream.hpp` 会把 libstdc++ iostream 带入链接，仅建议在 Flash 充足的目标或主机端使用；F103C8T6 64KB 固件不要包含。

## 测试

`tests/test_textlib.cpp` 使用假 `BitmapSink` 覆盖：内置字体数据/缩放/自定义字形与回退、`Begin` 尺寸上限、`Present` 两遍层顺序与错误收尾、颜色/背景/反显/粗体/下划线像素、CR/LF/BS/TAB、自动换行与延迟换行、滚屏/反向滚屏、`CSI J/K/X/H/A/B/C/D/E/F/G/d/s/u`、SGR 基本与 256/RGB、OSC/字符集忽略、UTF-8 合法/分片/非法/过代理/过长、光标显隐、`TextStream` 十进制整数与失败状态。

```bash
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror ^
  -I../X-HiBer-OS/Interface/include -Iinclude ^
  -DXH_TEXTLIB_VERSION_STRING=\"0.1.0\" ^
  src/xh_textlib.cpp tests/test_textlib.cpp -o test_textlib.exe
./test_textlib.exe   # test_textlib: ALL PASS
```

## 第三方组件

内置 8×8 ASCII 字模来自 Daniel Hepper 的 `font8x8_basic`（Public Domain，基于 IBM/Marcel Sondaar 公有领域 VGA 字体），不属于 OIHS 管辖，仅转换为统一的 uint16 行格式。详见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)。

## 许可证

本项目采用 **OH IT'S HiBer'S SHIT 有限开源许可证（OIHS）版本 1.3**（OIHS 仓库：https://github.com/HiBer2007/OIHS）。非商业使用按 OIHS 授予的有限权利进行；商业使用、再分发及其他未明确授予的权利须取得书面 OIHS-UAL。贡献受 OIHS-CLA 管辖。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.3
