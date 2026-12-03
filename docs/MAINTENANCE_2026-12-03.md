# 2026-12-03 维护记录

## 源码入口

从公开仓库现有的 `ColdMatrix-GitHub-Ready.zip` 展开 `smart-cold-storage/` 下的 `PC_Control/`、`esp32-bridge/`、`stm32/`、`语音/` 和 `docs/`。原压缩包、原作者声明及固件配置保持原样；源码整理与功能修复分开提交。

STM32 的 285 个文件及语音工程均已展开并逐文件核对，与原 ZIP 中的对应内容完全一致。没有修改固件代码、设备映射、语音指令或工程配置。

CMSIS 保留工程引用的 `Include/`、`Device/` 和许可证；未展开工程未引用的 `Core/`、`Core_A/`、`DSP/`、`Lib/`、`NN/`、`RTOS/`、`RTOS2/` 与 `docs/`。这些目录仍完整保存在原 ZIP 中；已核对 Keil 工程与应用代码，不依赖这些排除目录。

## 修复

`PC_Control/advanced_pc_control.py` 的 `parse_body()` 增加以下检查：

- Content-Length 必须在 0 到原有的 1 MiB 上限之间。
- 实际读到的请求体长度必须与声明一致。
- JSON 根值必须为对象，避免数组、null、字符串等进入调用 `.get()` 的控制接口后返回 500。

这些无效输入现在走原有的 400 响应分支；原有对象请求和空请求体行为保持不变。没有调整阈值、设备映射、AI 控制策略、固件引脚或通信协议。

## 验证

本轮已在执行环境中运行 `python -m unittest discover -s PC_Control -p "test_*.py" -v`：5 个测试方法通过，包括原有模拟 ESP32 端到端测试与新增的 4 个请求体测试方法。覆盖连接、分段回执、设备控制、七项阈值同步、模拟 AI 成功/失败、非对象 JSON、负数/超大/非法长度、非法编码及截断请求体。

本次继续维护重新运行网关测试，5 项全部通过；核对 `stm32/MDK-ARM/111.uvprojx` 的 48 处源文件及包含路径引用，均存在。语音 XML 可解析。以上检查不等同于目标工具链编译或设备验收。

通过 Git blob 哈希核对远端网关内容与已测试实现一致：

| 文件 | Git blob SHA-1 |
| --- | --- |
| `PC_Control/advanced_pc_control.py` | `5ef7e4d3b759218c32bf7ac1b9b9771e900d91d1` |
| `PC_Control/test_request_validation.py` | `7149a5a6a9f8de03bb2d71344bb6c1f74faa01b9` |

测试没有连接真实 ESP32，也没有调用外部 AI 服务。既有 `docs/VALIDATION.md` 为随原归档提供的记录，本文件记录本轮结果。

## 硬件验证范围

本轮未使用原工程要求的 ESP-IDF、Keil 工具链完整编译，也没有连接开发板。需要在原开发环境编译固件，按原流程检查传感器、状态回执、阈值同步和网页操作。

## 原始归档校验

| 文件 | SHA-256 |
| --- | --- |
| `ColdMatrix-GitHub-Ready.zip` | `6acf4f4ad64ed7dd3d70838342a0db7ae0a749f4f8dcfcf00f6942607abb22d8` |
