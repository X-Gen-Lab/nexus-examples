# 应用与起始工程 / Applications and starters

本仓库只拥有应用组合、执行和产品级示范策略。CPU、SoC、provider、HAL 和通用组件
由固定 Nexus SDK 提供；不在示例中复制实现，也不建立运行时设备注册框架。

Examples own composition and execution. The pinned SDK supplies reusable
mechanisms; applications consume public faces and explicit component targets.

| 应用 / Application | 当前入口与范围 / Current entry and scope |
| --- | --- |
| `platform_reference` | Native 有限 GPIO/UART；四板两后端 / Main matrix reference |
| `uart_owner_runtime` | 多 producer、取消、排空、join、启动失败 / Main matrix owner lifecycle |
| `sensor_spi` | Native BMP280 参考寄存器与 SPI endpoint / Finite host sensor example |
| `journal` | 文件 Flash 的关闭重开恢复 / File-backed persistence |
| `modbus_registers` | Native 授权、CRC、异常回复和 TX 完成 / Register policy |
| `shared_spi_runtime` | Native 两任务两端点；独立 F407 软件 fixture / Shared controller |
| `stream_recovery` | Native 流借用、loss、BUSY stop 和重启 / Backpressure and recovery |
| `industrial_control` | Native 控制、Modbus、Settings、健康及真实 SPI owner / Industrial composition |
| `network_gateway` | Native lwIP/TLS/MQTT 与独立宿主 peer / Network composition |
| `usb_configuration` | Native USBControl 合同；独立 F407 软件 fixture / Configuration application |
| [AT24C02](../recipes/storage/at24c02/README.md) | STM32F103RB、STM32F407ZG、GD32F403ZE 和 GD32F470ZG 共用只读入口 / Four assemblies, one read-only C entry point |
| `flash_maintenance` | 经测试执行的应用策略片段，无独立 main / Policy fragment |
| `uart_fifo_acquisition` | 经测试执行的有限 UART workload，无独立 main / Workload fragment |

各目录 README 说明目标、执行范围和借用责任。Native 控制与模拟外部数据必须显式
选入；`industrial_control/native`、`network_gateway/native` 属于宿主支撑，不是
MCU 驱动或完整实物网关。软件 Board 的硅片路由不等于开发板的实际接线。

Per-application READMEs define execution and ownership. Native fixtures model
external input; host peers and POSIX lifecycle are not MCU drivers or physical
network qualification. Software Board routes do not establish fitted wiring.

## 应用层组合片段

[recipes 导航](../recipes/README.md) 按业务任务链接可复用片段，与独立应用共用
公开 SDK 合同，不新增 provider、默认板级路由或后台执行者。

| 任务 | 入口与范围 |
| --- | --- |
| GD32 开发板上电检查 | [GD32 板卡自检](../recipes/gd32-board-bringup/README.md) 同一个裸机入口支持梁山派 USART0 回显与 PD7 指示灯，以及 GD32403Z-EVAL 的 PF0 指示灯 |
| 检查独立 GD32F470 RMII 接线 | [DP83848C 链路诊断](../recipes/network/gd32f470_rmii/README.md) 识别 PHY、协商链路并核对 MAC 状态 |
| 检查 GD32F470 图像采集与拷贝 | [DCI 与 IPA 快照](../recipes/ui/gd32f470_dci_ipa/README.md) 从外部字节源采集一帧 RGB565，在 SRAM0 内验证复制，可选外接 ILI9341 8080-I 输出 |
| 电驱与机器人 | [控制配方](../recipes/control/README.md)从已安装 SDK 选择轴控制和电机组件，四种 Native 模型与 F407 相分流／单分流镜像分别验证，默认拒绝硬件激励 |
| 触摸与控制算法 | [触摸校准](../recipes/control/README.md)；[control_loop](../apps/industrial_control/control_loop.md) 组合真实 ADC stream、EMA、PID、PWM 与控制故障状态 |
| 数据库与快照 | [storage](../recipes/storage/README.md) 对比 KV/TS 的立即写入与 Settings 暂存／提交 |
| 运行与故障诊断 | [diagnostics](../recipes/diagnostics/README.md) 说明复制式观测、日志与故障处理的组合边界 |
| 更新与 USB 存储 | [network](../recipes/network/README.md) 说明更新准备和本地文件系统／MSC 独占交接 |

`control_loop` 是独立 C11 片段，不改变现有 `industrial_control` 的 BMP280/SPI/
Modbus 入口，也不为当前 Native Board 补造 ADC/PWM 连接。应用提供采集周期、
系数、接口和存储，并负责停止、排空与 join。各片段的局部开发测试不能代替正式
SDK 集成；实物校准、时序、掉电和 HIL 仍为 `not_executed`。

## 一致的应用合同 / Common application contract

1. 应用绑定稳定的公开端口和静态存储，显式调用 Platform start。
2. factory 获取已有接口；逻辑角色由 TOML 映射，不由运行时发现。
3. 应用创建任务、启动 scheduler 并推进 service；平台不隐式创建 worker。
4. 停止时关闭准入，继续取消与排空，acquire 观察最终 SETTLED。
5. join producer、owner 和观察者，撤回 IRQ/通知等引用后才回收存储。
6. 只在相应后端允许时停止 Platform；运行中的 FreeRTOS／ThreadX 仍保留内核时钟/Tick。

Applications explicitly own startup, tasks, service progress and shutdown. Factory
lookup allocates nothing and does not start hardware. Accepted descriptors and
buffers remain borrowed until SETTLED; cancellation, timeout and QUARANTINED do
not release them. Failed withdrawal retains storage and recovery responsibility.

## 共享 owner / Shared owners

UART 例中每个 producer 持有自己的 request、operation、payload 和通知，owner
独占 UART start/service/cancel。通知是提示，request predicate 才是完成依据。
Native 运行真实线程；FreeRTOS／显式 ThreadX 任务由应用启动；裸机使用显式协作推进。

Each producer retains independent storage. Only the owner services hardware;
notifications are hints and the settled predicate is authoritative. Native threads,
FreeRTOS/ThreadX tasks and cooperative baremetal progress are distinct execution
owners. The [UART owner README](../apps/uart_owner_runtime/README.md) provides the
independent F407 ThreadX build and real Linux-kernel lifecycle test; the nine main
presets keep their existing scope.

启动分别记录成功创建的通知、已运行的 Native 线程，以及每个内核任务启动候选。
启动返回错误也可能保留任务控制；只有候选撤回成功后才继续销毁通知或平台。
撤回返回 INVALID 或其他错误都保留责任并进入终止策略，不推断“没有资源”。
Native 线程创建后立即运行，后续失败须先关闭准入，
在 owner 继续排空时 join 已创建 producer。FreeRTOS／ThreadX scheduler 尝试启动之前，
未运行的静态任务可按创建逆序显式 discard；一旦尝试 scheduler 启动，不能再按
“从未运行”回滚。scheduler 意外返回进入终止策略并保留全部任务和平台状态。

Partial startup records successful notifications, running Native threads and each
kernel task-start candidate. A failed start can retain control; successful discard
must precede notification or Platform reclamation. INVALID does not prove absent
resources and retains the terminal responsibility. Running Native threads need
joined drain; unstarted kernel tasks use the pre-scheduler discard protocol.
After scheduler startup is attempted, its return cannot prove rollback is safe.
The terminal path retains storage and reports the first fault.

隔离策略的 step/deadline 预算只限定升级报告，不授权释放。后续 service 仍实际
执行，直到 provider 真正排空；首故障观察记录不证明输出电平安全。故障输出未绑定
或失败时保持 UNPROVEN，产品拥有实际输出、复位与恢复策略。

Escalation budgets do not revoke loans. Service continues while storage remains
retained. Diagnostic publication never proves electrical safety; product-owned
output and recovery actions require their own review.

## 传感器、协议与存储 / Sensor, protocol and storage

BMP280 使用短轮询 endpoint 和注入的时钟域，无隐藏 worker。Modbus 示例拥有
八个寄存器、写入授权、TX request/event 存储和模拟 DE；共享参考显式为
115200/8N1、每字符十位，不声称物理 RS485 或串行 Modbus 格式资格。

The sensor uses an explicit endpoint and clock. The register example owns its
policy and transport storage. Modeled direction and 115200/8N1 do not qualify a
physical RS485 transceiver or a complete serial Modbus installation.

Journal 选择文件路径、几何、独立区域和 workspace，关闭重开检查恢复。工业组合
在停止、排空和 join 后进入 Settings 维护窗口。Flash 片段要求显式授权、完整保留
sector 和 32 字节 RAM payload，程序单位必须整除 payload；失败不自动重试，也不
推断原子性或自动挑选 MCU Flash 分区。

Persistence geometry, partitions and maintenance are application decisions. File
reopen checks software recovery; physical brownout behavior is separate. Flash
maintenance reports actual progress without retries or atomicity promises.

## 流与软件工装 / Streams and software fixtures

流示例保持消费者借用的数据不变，耗尽容量后观察 LOSS；BUSY stop 停止新生产，
归还借用后再完成 stop 与 restart。失败 release 保留原 token；诊断只解释已复制
事实，不代替归还、排空或服务频率保证。Native 行为不证明 DMA 时序。

Streams retain immutable loans across capacity loss and failed stop. Releasing
loans permits later stop and restart; diagnostics never authorize reclamation.
Native execution does not measure DMA timing.

共享 SPI 工装使用 F407ZG、SPI1 PA5/PA6/PA7、PE4/PE3 两 CS，明确不是四块实板
已验收的双设备连接。显式 POSIX FreeRTOS 源码测试默认关闭；它使用平台开发
harness，并非默认 installed SDK 验收，也不建立 MCU timing 结论。

The shared-SPI fixture owns reviewed silicon routes only. The optional real
FreeRTOS POSIX application is source-only development support, disabled in the
main Native preset. It does not qualify hardware or expand installed acceptance.

## 五种起始工程 / Five starters

| ID | 精确选择 / Exact selection |
| --- | --- |
| `native` | 显式宿主模型 / Explicit host model |
| `qiming` | 启明 STM32F407ZG V3.1 |
| `sky` | 天空星 STM32F407VE 青春版 |
| `qiming-core` | 启明 STM32F407ZGT6 核心板 |
| `qiming-v41` | 启明 STM32F407 高配版 V4.1 |

每个模板有五份自包含文件，由 `templates/manifest.json` 绑定摘要；`.taplo.toml`
提供可选的精确版本编辑器 schema 关联。应用使用
`status`、`console` 强类型角色；问候 TX 真正结清后才停止。复制后不依赖例库中
其他目录。已知 ILI9341／XPT2046 型号不自动授权启用显示或触摸。

Starters bind their own files, assembly and optional pinned editor association;
copied projects have no dependency
on sibling example directories. Strong roles map through TOML. The finite greeting
settles before shutdown; known module identities do not enable peripherals.

构建与 create 命令见[构建指南](build.md)；四板和软件 fixture 边界见[板卡指南](boards.md)。
Build/create commands and hardware prerequisites are maintained in the linked guides.

按应用所有权选择入口 / Choose the starting point by ownership needs.

| 阶段 / Stage | 应用路径 / Application path |
| --- | --- |
| 简单 GPIO／UART / GPIO and UART | [独立起始工程 / Standalone starter](build.md#工程模板--standalone-starters) 写入一个 GPIO 并发送问候；应用在结清后停平台 / Write one GPIO and send a greeting before Platform stop |
| 有限异步单 owner / Finite asynchronous I/O with one owner | [Finite UART](../apps/platform_reference/README.md) 显式推进、取消及结清 / Drive service, cancellation, and settlement |
| 共享 owner 或连续流 / Shared owner or continuous stream | [UART owner](../apps/uart_owner_runtime/README.md) 管理多个 producer 的停止与 join；[stream recovery](../apps/stream_recovery/README.md) 管理消费借用、背压及重启 / Join competing producers or manage consumer loans and backpressure |

## 五条完整 I/O 使用路径 / Five complete I/O paths

以下复用现有应用目录，不创建另一套 provider、隐式任务或全局实例。先阅读平台的
[固定源码的 I/O 执行合同](../external/nexus/docs/guides/io-execution.md)，再选择实际模式。

| 用例 / Use case | 真实源码与配置 / Source and assembly | 退出责任 / Withdrawal |
| --- | --- | --- |
| 同步 GPIO / Synchronous GPIO | [main.c](../apps/platform_reference/main.c)、[Native TOML](../configs/native.toml)及[参考板配置](boards.md) | 逻辑 signal 显式极性；写入者退出后停止基础设施 |
| 有限 UART DMA / Finite UART DMA | [finite_uart.c](../apps/platform_reference/finite_uart.c)、[配置与命令](../apps/platform_reference/README.md) | 单步 service；取消不释放；结清后 finish，BUSY 保留 |
| 有限 SPI DMA / Finite SPI DMA | [finite_dma.c](../apps/shared_spi_runtime/finite_dma.c)、[配置与命令](../apps/shared_spi_runtime/README.md) | controller/endpoint 独立；TX/RX、CS 和 wire 完成后结清 |
| 连续 ADC / Continuous ADC | [adc_acquisition.c](../apps/stream_recovery/adc_acquisition.c)、[完整调用顺序](../apps/stream_recovery/README.md) | 完整 scan；归还原 loan，停止 source 并排空 READY/BORROWED |
| 连续音频 / Continuous audio | [audio_acquisition.c](../apps/stream_recovery/audio_acquisition.c)、[TX／RX／duplex 调用顺序](../apps/stream_recovery/README.md) | 按实际布局处理完整 frame，独立归还方向存储，完整停止后释放 |

请求预算用 `nx_deadline_finite_after`，拒绝溢出到无限等待。所有应用状态由调用者
持有；失败 release 保留原 token，QUARANTINED、BUSY、通知与诊断都不授权提前回收。
同一对象由一个执行者推进，需要多 producer 时使用已有 owner。各应用 README
给出独立 DMA 装配的构建命令。实板状态见相应板卡记录。

Each application advances a bounded step. Payloads remain disjoint from the full
application control object and live through settlement. Continuous blocks use
explicit pools and caller-owned scheduling; no automatic silence, sample replay,
reset or worker is introduced. The standalone DMA paths establish ARM linking;
application GoogleTests execute real C with external hardware ports controlled.
They do not establish physical DMA timing, audio continuity or analog accuracy.
