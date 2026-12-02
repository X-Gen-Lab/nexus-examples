# GD32 开发板自检

两块板共用同一套裸机应用和同一套 FreeRTOS 心跳应用。装配、时钟和逻辑信号取自指定 Nexus SDK 的板包。
使用含相应板包的 SDK 和 Arm GNU 工具链，从本目录构建。每块板使用独立
构建目录。

```sh
sdk=/absolute/path/to/nexus
for board in gd32f403z_eval gd32f470_liangshan; do
    cmake -S . -B "build/$board" -G Ninja \
        -DNexus_DIR="$sdk/cmake" \
        -DCMAKE_TOOLCHAIN_FILE="$sdk/cmake/toolchains/arm-gcc.cmake" \
        -DGD32_BOARD="$board" || exit 1
    cmake --build "build/$board" --target gd32_board_bringup || exit 1
done
```

| 板包 | 上电后的预期观察 |
|---|---|
| `gd32f470_liangshan` | GD32F470ZGT6，USART0 通过 PA9 TX、PA10 RX 输出一行板名，115200 8N1。前台逐字节原样回显收到的数据，PD7 上的 LED2 每 500 ms 翻转。 |
| `gd32f403z_eval` | GD32403Z-EVAL V1.1 设计，主控 GD32F403ZET6，PF0 上的 LED2 每 500 ms 翻转。此装配仅用 LED，保持 JP5/JP6 当前状态即可。 |

应用在裸机前台读取单调时钟，不创建任务。F470 的串口请求和发送缓冲具有
静态生命周期；发生隔离时保留至复位。独立构建只产生固件。向 F470 发送 32 个任意二进制字节并核对完整回显，包括零值；错误事件不发送。实物验收应记录
主控顶标、板版、映像摘要、探针与供电，然后分别观察冷启动串口和 LED 周期。
本示例的物理 HIL 状态为 `not_executed`。

使用含 FreeRTOS 后端的 GD32 SDK，可在上面的 CMake 命令中加入
`-DGD32_BACKEND=freertos`，并选用新的构建目录。两块板均使用一个静态任务，
每隔 500 ms 切换一次同名逻辑 LED。静态任务栈为 1024 字节，等待使用 OS
单调时钟。该装配只选择 LED，串口回显由梁山派裸机装配提供。当任务退出时可在调试器查看
`s_result`。实物节拍待板上测量。

GD32F403Z-EVAL V1.1 的 U4 是 AT24C02C，I2C0 使用 PB6/PB7，七位地址为
`0x50`。为裸机命令增加 `-DGD32_DEMO=eeprom-read`，固件会通过公共
`Nexus::AT24C02` 组件读取偏移 0 起的 8 个字节并停止平台。在调试器中查看
`s_read_status` 和 `s_eeprom_bytes`。总线事务依次发送字地址、重复 START、
读取和 STOP，程序没有 EEPROM 页写入操作。板上应答和字节内容待实物验证。

### 梁山派 RGB 色条

选 `-DGD32_BOARD=gd32f470_liangshan -DGD32_DEMO=rgb-bars`，使用裸机后端。
该示例针对 GD32F470ZGT6、U2 W9825G6KH-6I 和 FPC2 的 C7380512
800 × 480 RGB565 屏模组。准备好一帧后才打开背光；保持一秒后熄灭并停止扫描。
U2 起始处的 768,000 字节用作专用帧存。CPU 归还窗口后显示控制器接管，
关闭时保留描述符直到停止成功。实板接线、实际颜色和帧率等待板上确认。

Use the bare-metal `rgb-bars` profile on the Liangshan F470ZGT6 with the
C7380512 FPC2 panel fitted. The application fills the first 768,000 bytes
of U2 SDRAM with eight vertical RGB565 bars, hands the frame to scanout,
then enables its backlight for one second and shuts down. Supply and panel
timing require verification on the fitted board.
