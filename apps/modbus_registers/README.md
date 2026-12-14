# 授权寄存器示例 / Authorized register example

本例在 Native 组合八个寄存器、写入联锁、Modbus RTU、内存日志和公开 UART。
普通写入成功；未授权的受保护写入返回异常且保持原值。应用核对 UART TC、回复
字节及 CRC，拥有 request/event、缓冲、日志预算和模拟方向状态。

The finite host application owns register policy and transport storage. It checks
normal and denied writes, response CRC, wire completion and shutdown through real
application code. Modeled direction does not establish RS485 electrical behavior.

[串口适配器](modbus_uart.h)也供工业控制示例使用。每次服务前检查同域绝对截止值，
等于截止值即超时。Native 自动 IRQ 每次最多推进一个字节或一次 TC，卡住的时钟
也只能执行“回复长度加一次 TC”这么多步。失败后保留尚未结清的请求、字节和发送方向，
用新的有限预算重试清理。短传输不能算作成功回复。

The [UART adapter](modbus_uart.h) is shared with the industrial example.
Each service checks the finite deadline, including equality. Native automatic
IRQ advances one byte or TC per step, so the adapter caps progress at the
reply length plus one pass. Unsettled replies retain their storage and TX
direction through cancellation and a new cleanup attempt. A successful drain
also requires the full byte count.

共享参考明确为 115200/8N1、每字符十位，不据此声明完整串行 Modbus 安装资格。
运行[完整 Native 构建](../../docs/build.md)；实际收发器、DE/RE、终端和静默间隔由
产品装配与实板验证决定，当前为 `not_executed`。
The selected model framing is explicit. A physical transceiver, wiring and serial
installation need independently reviewed composition and measurement.
