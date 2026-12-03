ColdMatrix PC / ESP32 / STM32 控制中心

完整说明见仓库根目录 README.md。

首次使用：
1. 安装 Python 3.10 或以上，无额外 pip 依赖。
2. 将 gateway_config.example.json、thresholds_config.example.json、ai_config.example.json
   分别复制为去掉 .example 的同名 JSON 文件。
3. 根据 ../docs/HARDWARE.md 核对阈值动作和六路输出。
   原阈值示例存在温度对应照明等映射，不是可直接接负载运行的冷库策略。
4. 烧录配置了本地 Wi-Fi 的 ESP32 固件和 STM32 固件。
5. 双击 run_advanced_control.bat，访问 http://127.0.0.1:8765/。
6. 填写 ESP32 IP、HTTP 端口 80、TCP 端口 8288，连接后会自动同步阈值。

手机访问：
- 手机、PC、ESP32 处于同一局域网，使用启动窗口打印的手机地址。
- 若 Windows 防火墙阻止访问，查看并以管理员身份运行 allow_mobile_access.bat。
- 网页语音和 PWA 安装取决于浏览器权限和访问环境。

AI 分析：
- 在网页配置自己的密钥，PC 在进程内存保存，ESP32 保存在 NVS。
- PC 也可从环境变量 DEEPSEEK_API_KEY 读取密钥。
- 自动通道优先使用已配置密钥的 PC，否则经 ESP32 请求。
- 不配置 AI 仍可使用基础监测与人工控制。

控制确认：
- 支持六路输出的固件回执和周期报告，不是物理负载反馈。
- STM32 上电后需要重新下发阈值。
- 当前策略不区分过高/过低动作，没有回差或压缩机保护。

在仓库根目录运行已有集成测试：
python -m unittest discover -s PC_Control -p test_gateway.py -v
