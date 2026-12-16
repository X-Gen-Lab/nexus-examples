# 单母线分流软件参考

按[独立链接命令](README.md#分别链接相分流和单分流)选择 `single`。
[single_shunt.cmake](single_shunt.cmake) 提供 `example_motor_drive_single`，
与相分流共用 [control.c](control.c)。[single_shunt.c](single_shunt.c) 负责端口映射，
通过 `Nexus::CurrentControl` 调用 `nx_current_reconstruct_bus`，通过
`Nexus::ModulationBus` 调用 `nx_modulation_bus_plan`。两种库在一个镜像中互斥。

```text
已采用两矢量计划 → 两次原始 DC 电流码 → Current 重构 A/B/C
                                              ↓
                 实际 Drive／Motor → alpha/beta 电压
                                              ↓
                      bus planner → 完整 PWM＋两采样计划
                                              ↓
                    最终量化电压 → dq tracking，完整计划交 provider
```

## 选择与投入条件

选择 `NX_MODULATION_SINGLE_SHUNT`、`phase_samples=1`。provider 必须声明 `dc_link=true`，
相电流 count／mask 为零。DC 电流使用标定槽 0；未安装的其余传感器槽可以全零。
独立母线电压来源与 DC 分流电流不是同一测量。

当前无相移的边沿 PWM 在等 duty 时没有两个独立有效矢量，不能用零电压建立
首次采样。产品必须另行完成真实投入资格，包括[主栈与抢占验证](station.md#主栈与抢占)，
并提供有限启动预算、非零 `bootstrap_voltage_ab` 和 `bootstrap_bus_voltage_v`。
后者是产品提供的投入阶段母线参考。`example_motor_drive_reference()` 将两项置零，
单电阻示例的 `main` 仅为软件配置填入演示值，始终保留 `commissioned=false`。

首计划按该明确电压产生可观测 PWM。参考 generation 1 的有限投入阶段也使用
该明确电压，并把最终量化电压回送 tracking；实际快环仍检查启动期限。
后续 generation 使用正常控制输出，无窗口时返回 `UNSUPPORTED` 并进入既有退出
流程。不会自动注入最小脉冲、相移或虚构电流；本参考不宣称覆盖任意零速工况。

## 来源、存储与退出

首点须在 IRQ 延迟和重装预算之后。两点间隔须大于转换、IRQ 及重装预算之和，
第二点还须为计算及最终写入留出时间。每次捕获都要核对同一 epoch、原计划
sequence、两个 trigger tick 及各自开关矢量。电流重构
保留两次观察及最后转换的整个 `scan_span_us`，按 BOUNDED 时序表达有界偏斜，
不把计划 tick 当成实测模拟孔径。产品另行证明该偏斜的电流变化误差可接受。

完整两点 descriptor 位于已声明并借出的 context 内，provider 验证后复制；
不能返回 callback 栈上的 descriptor。一次规划失败不会改写上次 descriptor
或部分输出。既有停止与 `SETTLED` 会合负责释放全部会话借用，禁止提前重用。

`single_shunt_contract` 在 Native 执行实际 Current、DC 规划器、Drive／Motor、
应用回调和退出。硬件由模型替代，模拟采样精度、硬件时序或功率板资格均未验证。
