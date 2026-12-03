# 2026-12-03 维护记录

## 源码入口

从公开仓库现有的 `ColdMatrix-GitHub-Ready.zip` 展开 `smart-cold-storage/` 下的 `PC_Control/`、`esp32-bridge/` 和 `docs/`。原压缩包、原作者声明及固件配置保持原样；源码整理与功能修复分开提交。

STM32 与语音工程仍位于原 ZIP 的 `smart-cold-storage/stm32/` 和 `smart-cold-storage/语音/`。需使用时仅提取对应目录至仓库根目录，保留已经维护的 PC 网关文件。本 PR 不包含 STM32 厂商依赖的展开副本。

## 修复

`PC_Control/advanced_pc_control.py` 的 `parse_body()` 增加以下检查：

- Content-Length 必须在 0 到原有的 1 MiB 上限之间。
- 实际读到的请求体长度必须与声明一致。
- JSON 根值必须为对象，避免数组、null、字符串等进入调用 `.get()` 的控制接口后返回 500。

这些无效输入现在走原有的 400 响应分支；原有对象请求和空请求体行为保持不变。没有调整阈值、设备映射、AI 控制策略、固件引脚或通信协议。

## 验证

本轮已在执行环境中运行 `python -m unittest discover -s PC_Control -p "test_*.py" -v`：5 个测试方法通过，包括原有模拟 ESP32 端到端测试与新增的 4 个请求体测试方法。覆盖连接、分段回执、设备控制、七项阈值同步、模拟 AI 成功/失败、非对象 JSON、负数/超大/非法长度、非法编码及截断请求体。

执行环境中断后，通过 Git blob 哈希核对远端提交内容与已测试的实现一致：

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
