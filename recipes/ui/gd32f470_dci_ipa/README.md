# GD32F470ZGT6 DCI 快照与 IPA 拷贝

示例使用 Nexus `3ff5880a` 的 `snapshot-raw` 和 `polled-fill-copy`。独立板包对应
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

## 梁山派 FPC2 的资源边界

当前 DCI 路线与梁山派 FPC2 的 TLI 路线共用 **PA4、PA6、PB8、PB9、PC6、PC7**。
配置器会拒绝冲突。LQFP144 数据手册表 2-4 中，DCI 的 HSYNC、PIXCLK 分别只在
PA4、PA6，重排数据引脚无法保留 FPC2 原接线。IPA 当前只接纳 SRAM0 的源和目标。
FPC2 的 TLI 要求 U2 SDRAM `0xC0000000` 窗口内的 800 × 480 RGB565 帧
（最少 768,000 字节）。现有 RGB32
时钟装配也只审核梁山派的 SDRAM、FPC2 扫描和背光。组合摄像头与 FPC2 要先解决
板级信号冲突，再验证时钟配置与 SDRAM 交接。[梁山派板包](https://github.com/X-Gen-Lab/nexus/tree/3ff5880a2028cc323528dbf863dc54f647a880a5/boards/gd32f470_liangshan)
