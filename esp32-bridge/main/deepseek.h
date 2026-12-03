#ifndef DEEPSEEK_H
#define DEEPSEEK_H

#include <stdbool.h>
#include <stddef.h>
#include "protocol.h"

// DeepSeek API 配置。密钥只保存在 ESP32 NVS，不再写入源码或固件常量。
#define DEEPSEEK_API_URL    "https://api.deepseek.com/chat/completions"
#define DEEPSEEK_MODEL      "deepseek-v4-flash"
#define DEEPSEEK_RESP_BUF   8192
#define DEEPSEEK_TIMEOUT_MS 45000

/**
 * @brief 初始化 DeepSeek 模块
 */
void deepseek_init(void);
bool deepseek_set_api_key(const char *api_key);
bool deepseek_api_key_is_configured(void);

/**
 * @brief 向 DeepSeek 发送对话请求（带传感器上下文）
 *
 * @param user_message  用户输入的问题
 * @param sensor_data   当前传感器数据（可为NULL）
 * @param response      输出缓冲区，存放AI回复
 * @param response_len  缓冲区大小
 * @return true 成功, false 失败
 */
bool deepseek_chat(const char *user_message, const SensorData_t *sensor_data,
                   char *response, size_t response_len);

#endif
