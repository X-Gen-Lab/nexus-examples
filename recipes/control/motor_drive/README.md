# PMSM 电流与轴控制组合

[main.c](main.c) 通过 `nx_factory_power_stage_ref(NX_POWER_STAGE_REF_DRIVE)`
取得只读接口。[control.c](control.c) 组合 SDK 的轴控制、快环、电流换算和调制。
应用拥有参数、参考与反馈存储、外环执行和退出。PowerStage 独占选定 PWM、ADC、
触发和 IRQ。组件与参数迁移见[控制配方](../README.md#从示例内核迁移)。

相电流、单电阻和可选 RTT 的 ARM 入口均保留 `commissioned=false`。
`example_motor_drive_reference()` 只提供软件参考值。主程序完成冷态启动与配置
检查后，在 PowerStage 会话准入前拒绝激励。两份 TOML 的 2048 B 主栈仅用于
冷态检查。**请勿直接改变该标志启用功率级**。产品必须重新选择栈容量、确认
标定和转子初始相位，并按[工装记录](station.md#主栈与抢占)验证中断抢占余量。

```mermaid
flowchart LR
    A[Task Axis] --> R[有限 dq 参考 SPSC]
    R --> D[IRQ Drive/Motor]
    O[PowerStage 捕获] --> C[标定与重构]
    C --> D
    E[带时间的角度] --> D
    D --> M[联合调制/采样规划]
    M --> P[完整 PWM/触发/周期计划]
    P --> O
    D --> F[连续控制反馈 SPSC]
    F --> A
    D --> T[独立可丢遥测]
```

## 单一配置与执行者

1. 同一个 Task 用 `example_motor_drive_reference()` 取得软件配置。为每轴提供独立、
   初始清零且地址稳定的 `example_motor_drive_t`。`example_motor_drive_initialize`
   要求配置、端口和外部交接队列与实例分离。校准身份、版本、编码器和控制参数
   全部通过检查后才写入实例。配置按值复制，指向的外部队列须保持有效。
2. `example_motor_drive_start` 在 `commissioned=false` 时返回 `NX_ERROR_STATE`，
   不提交会话。已授权的软件模型先读 PowerStage 的 `clock_epoch`、周期和采样能力，
   绑定 Axis 与 Motor，初始化两个独立的四槽队列和反馈分频器。发布有限启动参考
   generation 1，准备序号 0 的整组计划，再调用 `nx_power_stage_start`。
3. 拒绝启动不保留借用。接纳后，只有 IRQ 可改动回调 context 内的快环状态。
   Task 持有 Axis，发布参考并取得连续反馈。双方只读实例内的配置。IRQ 不等待
   Task，不执行网络、存储、外部传感器总线事务或动态分配。
4. 第一帧校验计划并建立采样及编码器起点，下一帧开始执行 `nx_drive_step` 并
   建立反馈起点。收到第一个完整反馈区间后 Task 才使能 Axis、接纳初始命令，
   后续区间推进外环。预热不能合成速度、补序号或延长启动授权。

`example_motor_drive_accept()` 接纳完整有限 Axis 命令，保留原始 receipt、sequence
和 valid-until。它在首个连续反馈前返回 BUSY；接纳不是 IRQ 采用或物理运动。
初始 CURRENT／VELOCITY／POSITION 由配置选择，外部新命令经过同一实际 Axis。
模式切换遵守 Axis 的 READY 条件。

## 测量、规划和时效

- 每次回调检查 64 位 epoch、连续序号、`plan_sequence`、trigger tick 与相掩码。
  起点不得早于借用，后续载波严格相接。时间均来自同一时钟域，满足
  `sample_at <= observed_at < planned_apply_at`。`sample_at` 由触发计划换算，
  `observed_at` 表示软件取得样本的时刻，`planned_apply_at` 是下一载波边界。
  实际采样孔径与物理更新时刻需要独立测量。
- [相分流适配](phase_path.c)按掩码提取原始码，独立测量只有两相时由
  `nx_current_convert` 重构第三相。只有三路独立测量才能用三相和检查传感一致性。
  顺序采样的 `scan_span_us` 受配置和标定偏斜上限约束。
- 快环每步最多采用一条 FIFO 参考。`nx_drive_step` 产生电压决策，选定规划器
  同时计算脉冲起点、宽度和下次触发。按输出电角度将最终量化电压转回 dq，
  用同一序号调用一次 `nx_drive_track_voltage`，再交付序号加一的完整计划。
  无有效采样窗口时拒绝，不能沿用旧计划或另调固定占空比入口。
- 调制使用 provider 给出的完整载波、占空范围、对齐方式和采样槽。有效
  `commit_before_ticks` 已计入共享域预留。末次触发时刻加上转换、IRQ、计算及
  最终写入保护所需时间后必须严格早于该边界。预算检查不证明 MCU 实测执行时间。
- 没有母线或角度观测时拒绝。可从选定 provider 的有效 ADC 或编码器取数。
  一旦显式绑定 `example_bus_queue_t` 或 `example_rotor_queue_t`，对应队列即为
  唯一权威来源。缺样、错域或到期时不能回退到板上读数、补零或刷新原始期限。
- 绝对角度的 Task reader 使用独立 `as5047p_rotor.h` 与
  `example_as5047p_rotor`。IRQ 只从有界 handoff 取得或复用未过期快照，不执行 SPI。
- 没有母线 ADC 路线时，可显式提供 `bus.h` 的带来源、epoch 和原始期限的快照。
  普通 `example_motor_bus` 无 I2C 依赖；可选 `bus_ina226.h` 仅在 Task 执行真实
  one-shot begin/poll，转换起点是保守来源时间，不是实测孔径。轮询不刷新期限，
  快照必须覆盖 planned-apply。每个快环使用自己的 SPSC，不能共享消费游标。

`last_feedback` 只保存 Task 实际取得的连续记录。`reference_generation` 对应快环
实际采用的参考，`command_sequence` 关联命令。`accepted_iq_a` 为接纳值，不可当作
绕组电流测量。`compute` 发布的遥测先于 provider 写入。即使计算成功，写入仍可能
失败。核对 provider 的故障和 `completed_cycles` 来区分候选与提交，实际 PWM 采用
还需独立观测。

## 授权与退出

运动命令期限、快环参考期限、启动预算和会话借用分别维护。Task 每次只发布有限
参考；过期的原始命令不会被排队刷新。正常停车由 Axis 在本地有限会话内计算；
Task 失联或快环参考过期由快环拒绝并交由 provider 抑制、撤回。
普通 RUNNING 参考不超过原命令截止；外环提前保留最大 Task 间隔及一个快周期
进入真实 STOPPING。只有本地停车参考使用独立有限停车授权。默认快环参考
期限 4 ms，不意味着已经实测 MCU 最坏执行时间。

`example_motor_drive_set_limits()` 在 Task 接纳完整有限电流范围，先进入实际 Axis
计算与抗饱和，再发布参考。新预算截止必须覆盖已发布非 bootstrap 参考的截止
高水位，不清空在用 FIFO。收紧预算需等快环采用，不能作为瞬时硬件能量保护。
预算到期即使没有新反馈也停止准入，后续参考不能延长原预算。

本地编码器位移采用明确有限运行窗口；最坏累计 count 超过保守 f32 精度范围时
初始化拒绝。电角换相先对每转计数取模，不能以失去多圈精度的绝对浮点位移替代。

同一 Task 负责启动、外环、参考发布以及 `accept`、`set_limits`、`step` 和 `stop`。
它也是 `nx_drive_inhibit` 的唯一调用者。[CiA402 适配](../../network/cia402_motor/README.md)
也在这个 Task 中推进。回调失败时，IRQ 只在自己的 Motor 锁存首因并返回错误。
F407 provider 立即触发故障处理并抑制输出。Task 根据请求状态和 provider 状态
关闭准入，不通过读取借出的快环 context 来判断故障。

`step` 先推进 provider 的 service。service 返回 BUSY 时，处于 ACTIVE、运行中且
无故障的请求仍可处理外环反馈。故障、DRAINING、QUARANTINED 或 SETTLED 状态关闭
新命令与预算准入，停止取反馈和发布参考。

`example_motor_drive_stop` 请求撤回会话。超时、取消、输出已关闭或撤回失败时，
仍须保留原 session、context、队列和端口，继续调用 `example_motor_drive_step`
推进退出。只有 acquire 观察 SETTLED 并读取最终结果后，Task 才能访问原回调
context。硬件停止、会话结清与机械停稳分别确认。故障不会自动清除或重新启动。

活动会话中，本次状态查询已报告的故障优先于限值到期。结清后，Task 才核对
Motor 独立锁存的回调故障。后续取消和重试撤回不会覆盖这些故障。若状态查询
持续失败、Task 尚未发布抑制，单凭无时间戳的提交结果无法判断硬件提交失败与
Task 超时的先后。此时保留 Task 首个可见原因，另用 `session.base.result` 查看
提供方终态。

独立四项遥测通道满时丢新记录并累计 dropped，不影响控制。consumer 的 BUSY
保留整条记录；跨设备编码由 Task 适配器负责，结构 padding 不是稳定协议。
重新初始化要求会话结清、遥测排空、双方执行者与外部观察者全部 join。

## 精确范围与验证

本地 `assembly.toml` 仍是 STM32F407ZGT6、TIM8、ADC1 与 TIM4 的 1 kHz 边沿对齐
软件路线，没有已审核的物理功率 PCB。它不建立 20 kHz、采样精度或真实电机运行资格。
相分流与单分流的选定引脚、校准身份、BKIN 和活动链路验收记录见 [工装清单](station.md)。

`motor_drive_google` 执行真实公共组合，覆盖动态 Axis 目标、标定身份、完整计划、
有限期限、停机失败借用、遥测拥堵与退出。相邻 `dual_motor_drive` 配方用两个独立
PMSM 模型执行完整电流／速度／位置链；这是软件模型证据。

真实电气、控制稳定性、WCET、死区与保护测试保持 `not_executed`。

## 分别链接相分流和单分流

先[导出锁定的 SDK](../README.md#从锁定源码导出-sdk)并准备 ARM 工具链。
以下命令只生成镜像和检查报告。两个镜像共用 `Nexus::AxisControl`、
`Nexus::DriveControl`、`Nexus::CurrentControl` 和 `Nexus::IOPowerStage`。
Drive 传递链接 `Nexus::MotorControl`。各自的采样适配与规划器如下。

| `EXAMPLE_MOTOR_CURRENT_PATH` | 装配及应用库 | 规划器 |
| --- | --- | --- |
| `phase`（默认） | [assembly.toml](assembly.toml) 和 [example_motor_drive](firmware.cmake) | `Nexus::ModulationPhase` |
| `single` | [single.toml](single.toml) 和 [example_motor_drive_single](single_shunt.cmake) | `Nexus::ModulationBus` |

```sh
for mode in phase single; do
  target=motor_drive_reference
  if [ "$mode" = single ]; then target=motor_drive_single_reference; fi
  out="$work/motor-$mode"
  cmake -S recipes/control/motor_drive -B "$out" -G Ninja \
    -DNexus_DIR="$prefix/lib/cmake/Nexus" \
    -DNEXUS_EXPECTED_SOURCE_REVISION="$revision" \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/cmake/toolchains/arm-gcc.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-fstack-usage \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DEXAMPLE_MOTOR_CURRENT_PATH="$mode"
  cmake --build "$out" --target "$target" --parallel 2
  cat "$out/bin/$target.resources.json"
  arm-none-eabi-nm --print-size --size-sort --radix=d "$out/bin/$target.elf" \
    | grep -E ' (s_drive|s_latest|s_telemetry|nx_modulation_(phase|bus)_plan)$'
done
```

如显式传入 `NEXUS_ASSEMBLY_FILE`，必须精确匹配所选模式；冲突直接拒绝。
更细的来源与限制见 [单分流合同](single_shunt.md)。

单分流路线只有 DC-link ADC，需独立的母线电压与转子观察。有限启动还需要单独
授权的非零电压和投入母线参考。该参考不能替代后续测量。无两个可观察窗口时
规划失败，当前 F4 边沿对齐路径不移动脉冲或自动注入电压。默认入口保留
`commissioned=false`。

## Task 遥测与显式 RTT

`observation.c` 在 IRQ 只发布四项有界值快照。`sample.dc` 和 `plan.dc` 不跨 IRQ
保存；选定 single 库通过公开编译要求 `EXAMPLE_MOTOR_DC_OBSERVATION` 为各槽保留
独立 DC capture／plan 值。普通 phase 库没有这份扩展存储，两库继续按镜像互斥选择。
两叶公开不同的 `EXAMPLE_MOTOR_CURRENT_PATH` compatible-interface 值；CMake 在同一
消费者链接两叶时拒绝生成，不能依靠静态 archive 的同名符号检查布局冲突。
观察可以按值复制，不能在 Task 解引用原始 callback 或算法 context 的指针。

按上面的命令读取本次 ELF 符号。`s_drive` 包含控制对象、交接队列和四槽观察，
默认入口另有 `s_latest`。RTT 配置改用 `s_telemetry`，还需统计上下行缓冲。
对照同一构建的 `compile_commands.json`、`bin/*.map` 和符号表核对规划器选择。
`bin/*.resources.json` 给出整镜像用量，已计入主栈预留。不能把实例尺寸或主栈
再次累加到总数。实测栈峰值与 MCU 时序仍待独立验证。

默认 main 仍只保留最近观察，不激励未 commissioning 的功率级。显式配置
`-DEXAMPLE_MOTOR_RTT=ON` 才链接并初始化 SEGGER RTT 通道 1：512 B uplink、16 B
downlink，名称与 ring 均为 image-lifetime 静态存储。没有 debugger 时不等待，
RTT SKIP 拒绝完整帧，观察通道满则丢新记录并累计损失；快环继续遵守自己的合同。

`telemetry.c` 的 Task sink 每次最多调用一次同步 copy port。短写／BUSY／错误保留
已提交 offset 和原 channel head，重试不重放前缀；整个 frame 被接受后才释放记录。
port 不得保留 bytes；异步 UART／DMA 必须先由自己的 settled 适配器结束借用。
RTT adapter 通过既有 `nx_rtt_log_sink` 写入，SUCCESS 才报告整帧长度。诊断背压
不延长运动参考，不使 Task 或 IRQ 等待输出。

wire version 1 固定为 116 字节，各整数按 little-endian 独立编码，不传输 C struct
或 padding。它是诊断摘要，不是完整控制命令、机械状态证明或认证协议。

| offset／字节数 | 字段与单位 |
| --- | --- |
| 0／4，4／1，5／1，6／2 | `NXMT`、version、flags、总长度 |
| 8／4，12／4 | 同版本 Nexus result 数值；Task 最近观察到的累计 dropped，饱和值表示至少这么多 |
| 16／8，24／8 | 采样 sequence、Core clock epoch |
| 32／8，40／8，48／8 | 计划采样参考、软件观察、计划输出边界，单位 µs；均不是实测物理孔径／采用回执 |
| 56／4，60／6，66／2 | 原始 encoder count、A／B／C ADC codes、母线 ADC code |
| 68／12，80／4，84／8 | 计划 A／B／C duty ticks、trigger ticks、plan sequence |
| 92／4，96／4，100／8，108／2 | scan span µs、两路 DC codes、两次计划采集 ticks、两个开关矢量 |
| 110／1，111／1，112／4 | 实测相数、phase mask、所选 carrier tick Hz |

flags bit 0 表示计划有效，bit 1／2 分别授权母线／encoder 字段，bit 3 授权 DC
字段；其他 bit 为零。phase mask 只授权真正测量相；原始 code 仍需产品标定。
失败记录不编码有效计划；无效可选字段编码零。dropped 在一个 pending frame 中
冻结，新观察值只进入下一帧。消费、传输接纳、debugger 收到和持久化是不同事实。

## 真实 provider C 的软件集成

`tests/apps/motor_control/provider.cmake` 只在显式
`EXAMPLE_MOTOR_PROVIDER_MODEL=ON` 时接入源码 checkout 的生产 F407 provider C。
模型只替换 MMIO、IRQ、CPU 和时间叶，不复制控制算法，不进入 SDK 或 ARM image。
业务 `control.c` 继续只使用公共接口，测试组合才可以引用 package 私有类型。

```sh
cmake -S . -B "$work/motor-provider" -G Ninja \
  -DNEXUS_SOURCE="$PWD/external/nexus" \
  -DNEXUS_ASSEMBLY_FILE="$PWD/configs/native.toml" \
  -DNEXUS_TEST_SUPPORT=ON -DNEXUS_ENABLE_SANITIZERS=ON \
  -DEXAMPLE_MOTOR_PROVIDER_MODEL=ON
cmake --build "$work/motor-provider" --target motor_provider_test --parallel 2
ctest --test-dir "$work/motor-provider" -R '^motor_provider_google$' \
  --output-on-failure --no-tests=error
```

正常用例执行六个有限周期，覆盖从模拟 ADC 寄存器取数、Current／Motor／Modulation、
Axis 参考交接、完整 CCR 提交及最终撤回。负例检查非法电流、CCR4 写入失败时
完成计数不前进、拒绝输出撤回后的 QUARANTINED 与重试。
模型须提供载波回绕时的 UEV，不能跳过 provider 的相位检查。无先发故障时，
主动 stop 成功撤回的 session 结果为 CANCELLED。SETTLED 才归还原借用。
该源码开发测试不授予封存 SDK、真实采样孔径、MCU WCET 或实板资格。
