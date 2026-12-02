# GD32F470ZGT6 DCI、IPA 与可选 ILI9341

默认装配可使用 Nexus `fab04498` 提供的 `snapshot-raw` 和 `polled-fill-copy`。独立板包对应
LQFP144 主控和外接 8-bit CMOS 图像源，供电、时钟和同步信号由外部提供。主控运行
IRC16，应用裸机前台执行，不配置摄像头控制总线。

| DCI 信号 | GD32 引脚（AF13） |
| --- | --- |
| PIXCLK、HSYNC、VSYNC | PA6、PA4、PB7 |
| D0、D1、D2、D3 | PC6、PC7、PC8、PC9 |
| D4、D5、D6、D7 | PC11、PB6、PB8、PB9 |

外部源使用与 MCU 兼容的 3.3 V I/O，提供上升沿采样时钟（最高 1 MHz）和低有效
HSYNC、VSYNC。发送 8 行，每行 8 个 RGB565 像素、16 字节。每个像素低字节先行；
例如 `0xF800` 发送 `00 F8`。完整帧共 128 字节，行长正好为四字节整数倍。
DCI 使用 DMA1 通道 1／请求 1，DCI 与 DMA 中断号分别为 78、57。IPA 由前台轮询。
[GD32F470 数据手册第 112 页](https://www.gd32mcu.com/data/documents/datasheet/GD32F470xx_Datasheet_Rev2.3.pdf#page=112) · [GD32F4xx 用户手册表 10-3、第 11／22 章](https://www.gd32mcu.com/data/documents/userManual/GD32F4xx_User_Manual_Rev3.5.pdf)

## 构建与调试

```sh
sdk="$PWD/external/nexus"
cmake -S recipes/ui/gd32f470_dci_ipa -B build/gd32f470-dci-ipa -G Ninja \
    -DNexus_DIR="$sdk/cmake" \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/cmake/toolchains/arm-gcc.cmake" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/gd32f470-dci-ipa
```

命令从示例仓库根目录运行。使用 `gd32f4xx` 裸机安装 SDK 时，`Nexus_DIR` 指向
`lib/cmake/Nexus`，工具链取自 `share/nexus/src/cmake/toolchains/arm-gcc.cmake`。
输出位于构建目录的 `bin/gd32f470_dci_ipa.elf`。装配分配 2 KiB 主栈，Flash 上限
32 KiB，静态 RAM 与主栈合计上限 8 KiB，未分配 libc heap。

采集与拷贝共用一个 1 秒绝对期限。DCI 报告 `SETTLED` 且发布整帧后，应用借用
SRAM0 中的源帧，调用 IPA 拷贝到另一块 128 字节缓冲区。等待 IPA `SETTLED` 后才
比较字节并归还源帧。IPA 拒绝接纳时源帧可以直接归还。超时请求取消，随后尝试
停止 IPA；若仍未结清，程序保留源帧、两个缓冲区和平台状态，以便恢复前核对所有权。
调试器中观察 `s_result`、`s_cleanup` 和 `s_copy`。两项结果均为 `NX_SUCCESS` 时
拷贝字节已核对且平台已退出。实板 HIL 状态为 `not_executed`。

## 外接 ILI9341 参考装配

带屏装配需要提供 GD32F470 `EXMC_LCD/async16`、`parallel16` 和
`Nexus::ILI9341` 的 SDK。当前示例锁的 `fab04498` 可运行默认快照装配。验证所用
平台候选为 `f91d377e`。使用带上述接口的 SDK 源码或安装包，单独构建带屏装配。

```sh
sdk=/path/to/nexus-source
cmake -S recipes/ui/gd32f470_dci_ipa -B build/gd32f470-dci-ipa-display -G Ninja \
    -DNexus_DIR="$sdk/cmake" \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/cmake/toolchains/arm-gcc.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DNEXUS_VISION_ILI9341=ON
cmake --build build/gd32f470-dci-ipa-display
```

`assembly-display.toml` 在同一组 DCI 引脚外声明 EXMC 8080-I x16。面板接口绑带
为 `IM[3:0] = 0001`。主控使用 AF12，以下接线适用于独立 LQFP144 软件参考载体。

| ILI9341 信号 | GD32 引脚 |
| --- | --- |
| D0–D3 | PD14、PD15、PD0、PD1 |
| D4–D12 | PE7–PE15，按序连接 |
| D13–D15 | PD8、PD9、PD10 |
| CS、RD、WR、D/CX | PG10、PD4、PD5、PD11 |

独立线束连接摄像源与面板。按实际模块手册提供电源、接口绑带、硬件复位和背光，
连接共同地，并确认 I/O 与 MCU 的 3.3 V 电平兼容。软件读取 ILI9341 ID、执行
软件复位和休眠退出。EXMC 定时基于 IRC16，板上实际电平、时序、复位和显示结果待测。
[ILI9341 数据手册](https://cdn-shop.adafruit.com/datasheets/ILI9341.pdf)

IPA 完整结清且源帧已归还后，程序才访问显示总线。两个 SRAM0 像素缓冲均为
四字节对齐的 `uint16_t` 数组。DCI 和 IPA 使用字节视图，输入顺序为 RGB565
低字节在前。ILI9341 同步写入原生 16 位像素，不做字节交换。显示坐标从
(0, 0) 开始，提交 8 × 8 个像素，写完等待 1 秒再关闭显示。采集或 IPA 出错时
跳过显示。显示写失败保留完成前缀 `s_display_pixels`，随后用独立有限 deadline
尝试关闭显示。若关闭失败，保留显示绑定及平台资源，`s_cleanup` 保存具体错误。
装配预算为 Flash 48 KiB、静态 RAM 含主栈 8 KiB。未选显示的默认装配维持原预算。
HIL 为 `not_executed`。

## 梁山派 FPC2 的资源边界

当前 DCI 路线与梁山派 FPC2 的 TLI 路线共用 **PA4、PA6、PB8、PB9、PC6、PC7**。
配置器会拒绝冲突。LQFP144 数据手册表 2-4 中，DCI 的 HSYNC、PIXCLK 分别只在
PA4、PA6，重排数据引脚无法保留 FPC2 原接线。IPA 当前只接纳 SRAM0 的源和目标。
FPC2 的 TLI 要求 U2 SDRAM `0xC0000000` 窗口内的 800 × 480 RGB565 帧
（最少 768,000 字节）。现有 RGB32
时钟装配也只审核梁山派的 SDRAM、FPC2 扫描和背光。组合摄像头与 FPC2 要先解决
板级信号冲突，再验证时钟配置与 SDRAM 交接。[梁山派板包](https://github.com/X-Gen-Lab/nexus/tree/fab04498eb879df9ad1c4c0a267454f3ac878554/boards/gd32f470_liangshan)
