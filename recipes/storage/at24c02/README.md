# 跨厂商 EEPROM 只读示例 / Cross-vendor EEPROM reader

同一个 [C11 入口](eeprom_read.c) 通过生成的强类型端点和 `Nexus::AT24C02`
读取地址 `0x50` 的前八个字节。装配选择时钟与引脚，应用只负责启动、准入、
有限期限和退出。任务上下文中的唯一所有者串行执行这些步骤。程序不写 EEPROM。

One C11 entry reads the first eight bytes at the seven-bit address `0x50`
through the typed factory endpoint and `Nexus::AT24C02`. A single task-context
owner serializes startup, admission, the finite read and shutdown. Assembly
selection supplies clocks and pins. The program never writes EEPROM storage.

| 装配 / Assembly | 料号 / Part | 时钟 / Clock | 接线依据 / Wiring basis | 上限 / Limit |
| --- | --- | --- | --- | --- |
| [f103rb](assembly-f103rb.toml) | STM32F103RBT6 | HSI8 | PB6/PB7 外接软件工装 / external fixture | 80 kHz |
| [f407zg](assembly-f407zg.toml) | STM32F407ZGT6 | HSE8 PLL168 | 启明独立核心板 / Qiming Core | 100 kHz |
| [f403ze](assembly-f403ze.toml) | GD32F403ZET6 | IRC8 | GD32403Z-EVAL | 100 kHz |
| [f470zg](assembly-f470zg.toml) | GD32F470ZGT6 | IRC16 | PB6/PB7 外接软件工装 / external fixture | 100 kHz |

从仓库根执行。设置 `SDK` 为已搬迁且包含四个 MCU 包的完整 0.3.0 安装目录。
`REV` 必须与归档源码提交一致。先按[构建说明](../../../docs/build.md)准备工具链。

Run at the repository root with the locked toolchain on PATH. Set `SDK` to
the relocated 0.3.0 prefix containing all four MCU packages. The archive must
match the locked source revision.

```sh
set -eu
REV=$(python3 -c 'import json; print(json.load(open("dependencies/nexus.lock.json"))["commit"])')
for part in f103rb f407zg f403ze f470zg; do
  build="build/eeprom-$part"
  cmake -S recipes/storage/at24c02 -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DNexus_DIR="$SDK/lib/cmake/Nexus" \
    -DCMAKE_TOOLCHAIN_FILE="$SDK/share/nexus/src/cmake/toolchains/arm-gcc.cmake" \
    -DNEXUS_EXPECTED_SOURCE_REVISION="$REV" \
    -DNEXUS_ASSEMBLY_FILE="$PWD/recipes/storage/at24c02/assembly-$part.toml"
  cmake --build "$build" --target eeprom_read
done
```

读取以当前启动时钟的 5 ms 绝对期限为界。只有整页成功才发布
`s_eeprom_bytes`，需结合 `s_read_status` 和退出状态判断。退出码 0 表示读取和停止均成功，
1 表示启动失败，2 表示读取、组件停止或平台停止失败，3 表示部分启动未能清理。
失败后不要把旧数据当作新观测，也不要在未恢复的平台上继续业务。

The read uses an absolute deadline 5 ms from the current boot clock. The
debugger-visible `s_eeprom_bytes` changes only on a complete read. Check
`s_read_status` together with the exit status. Exit 0 means read and shutdown
succeeded, 1 means startup failed, 2 indicates read or shutdown failure, and 3
indicates unresolved cleanup after partial startup. Do not consume stale data
or resume business on an unrecovered platform.

四个镜像均为软件参考。实板状态为 `not_executed`。使用前另行核对 PCB 修订、
器件、电压、引脚复用、上拉和地址脚。ARM 链接不验证总线电气条件。

All four images are software references. Physical execution is `not_executed`.
Verify the actual PCB revision, fitted device, voltage, pin mux, pull-ups and
address straps independently before use.
