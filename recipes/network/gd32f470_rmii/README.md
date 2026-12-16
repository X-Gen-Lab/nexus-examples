# GD32F470ZGT6 + DP83848C RMII 链路诊断

此裸机示例面向 GD32F470ZGT6 LQFP144 与外接 DP83848CVV 的独立接线。
示例使用本仓所锁定 Nexus 1.0.0 中的 `gd32f470_rmii/assembly.toml`，选择 `raw-rmii` 模式。
`phy_wiring` 显式授权这套硬件，时钟审核使用 SDK 内的原板包路径。梁山派继续使用
自己的板包，其 PHY 型号和接线需按实际 PCB 核对。

| RMII 信号 | GD32 引脚（AF11） |
| --- | --- |
| REF_CLK、CRS_DV | PA1、PA7 |
| RXD0、RXD1 | PC4、PC5 |
| TX_EN、TXD0、TXD1 | PG11、PG13、PG14 |
| MDC、MDIO | PC1、PA2（MDIO 外部上拉） |

MCU 与 PHY 使用 3.3 V I/O。MCU 的 25 MHz 晶振与 PHY 独立时钟分开。
同一只 50 MHz ±50 ppm CMOS 振荡器持续驱动 PA1 和 PHY 的 X1。按 TI 数据手册设置
RMII、PHY 地址 1 和自动协商，完成外部复位和 strap 时序，并预留至少 84 ms 的 RMII
上电稳定时间。启动、DMA 复位和退出期间保持 PHY 供电与参考时钟。
[TI 数据手册](https://www.ti.com/lit/ds/symlink/dp83848c.pdf) · [平台接线依据](https://github.com/X-Gen-Lab/nexus/tree/7272b6424a691dee536e834f862576bc164587f7/tests/integration/assemblies/gd32f470_rmii)

## 构建与观察

从示例仓库根目录执行，使用 Arm GNU 工具链与 `dependencies/nexus.lock.json`
指定的 Nexus 源码。独立 SDK 选择 `--package gd32f4xx`，工程通过 `Nexus::DP83848` 链接 PHY 驱动。

```sh
sdk="$PWD/external/nexus"
cmake -S recipes/network/gd32f470_rmii -B build/gd32f470-rmii -G Ninja \
    -DNexus_DIR="$sdk/cmake" \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/cmake/toolchains/arm-gcc.cmake" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/gd32f470-rmii
```

使用独立安装 SDK 时，将 `Nexus_DIR` 指向 `lib/cmake/Nexus`，工具链取自该 SDK 的
`share/nexus/src/cmake/toolchains/arm-gcc.cmake`。固件在构建目录的
`bin/gd32f470_rmii_link.elf`。

连接支持自动协商的对端。应用在 `nx_platform_start` 成功后从强类型 factory 取得
MDIO 与 MAC，读取 TI PHY ID，并在同一个 3 秒单调时钟期限内通告 10/100 全双工、
等待协商。只有 PHY 报告链路已建立时才把实际速率和双工状态应用到 MAC，随后读回
MAC 的链路快照。应用仅作一次诊断，不借用数据帧、不发送数据包，也无需 IP 配置。

在调试器中观察 `s_start`、`s_link_result`、`s_mac_link` 和 `s_stop_result`。
启动和链路诊断成功时，`s_mac_link` 中的速率和双工状态是退出前的 MAC 快照。
断开对端后重新运行，预期协商超时且程序仍调用 platform stop。若停止失败，保留
板上供电、参考时钟和平台静态存储，以便按平台合同排查和恢复。

参考装配限制 Flash 为 64 KiB，静态 RAM 与主栈合计为 16 KiB，未分配 libc heap。
实板 HIL 状态为 `not_executed`。接线、真实协商和停机时序需要实测。
