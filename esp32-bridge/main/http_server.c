#include "http_server.h"
#include "protocol.h"
#include "uart_bridge.h"
#include "time_sync.h"
#include "deepseek.h"
#include "gb2312_conv.h"
#include "tcp_server.h"
#include "asrpro.h"
#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static const char *TAG = "http_server";
static httpd_handle_t server = NULL;

static char *receive_json_body(httpd_req_t *req, size_t max_len)
{
    size_t total = req->content_len;
    if (total == 0 || total > max_len) return NULL;
    char *body = malloc(total + 1);
    if (!body) return NULL;
    size_t received = 0;
    while (received < total) {
        int ret = httpd_req_recv(req, body + received, total - received);
        if (ret <= 0) {
            free(body);
            return NULL;
        }
        received += (size_t)ret;
    }
    body[received] = '\0';
    return body;
}

static esp_err_t send_json_object(httpd_req_t *req, cJSON *root, const char *status)
{
    char *payload = cJSON_PrintUnformatted(root);
    if (!payload) return httpd_resp_send_500(req);
    if (status) httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t result = httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
    free(payload);
    return result;
}

static void send_ai_text_to_stm32(const char *utf8_text)
{
    uint8_t frame[256];
    uint8_t gb2312[512];
    uint16_t frame_len;
    int converted = utf8_to_gb2312(utf8_text, gb2312, sizeof(gb2312));
    protocol_build_display_frame(frame, &frame_len,
                                 converted > 0 ? (const char *)gb2312 : utf8_text);
    uart_bridge_send(frame, frame_len);
}

static uint8_t device_to_system_ctrl(uint8_t pin, uint8_t on)
{
    static const uint8_t on_codes[6] = {0x16, 0x12, 0x10, 0x14, 0x18, 0x1A};
    static const uint8_t off_codes[6] = {0x17, 0x13, 0x11, 0x15, 0x19, 0x1B};
    if (pin < 1 || pin > 6) {
        return 0;
    }
    return on ? on_codes[pin - 1] : off_codes[pin - 1];
}

static const char index_html[] = "<!DOCTYPE html>"
"<html><head>"
"<meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>ESP32-S3 Monitor</title>"
"<style>"
"*{margin:0;padding:0;box-sizing:border-box}"
"body{font-family:Arial,sans-serif;background:#1a1a2e;color:#eee}"
".container{max-width:800px;margin:0 auto;padding:20px}"
"h1{text-align:center;color:#0f3460;background:#16213e;padding:15px;border-radius:10px;margin-bottom:20px}"
".grid{display:grid;grid-template-columns:repeat(2,1fr);gap:15px;margin-bottom:20px}"
".card{background:#16213e;border-radius:10px;padding:15px;border-left:4px solid #0f3460}"
".card h3{color:#e94560;font-size:14px;margin-bottom:8px}"
".card .value{font-size:28px;font-weight:bold;color:#eee}"
".card .unit{font-size:14px;color:#888;margin-left:5px}"
".status{display:flex;justify-content:space-between;align-items:center;margin-bottom:15px}"
".status .online{color:#4caf50;font-weight:bold}"
".status .offline{color:#f44336;font-weight:bold}"
".ctrl-section{background:#16213e;border-radius:10px;padding:20px}"
".ctrl-section h2{color:#e94560;margin-bottom:15px}"
".ctrl-row{display:flex;gap:10px;margin-bottom:10px}"
".ctrl-btn{flex:1;padding:12px;border:none;border-radius:8px;font-size:16px;cursor:pointer;transition:0.2s}"
".ctrl-btn.on{background:#4caf50;color:#fff}"
".ctrl-btn.off{background:#f44336;color:#fff}"
".ctrl-btn:hover{opacity:0.8}"
".ai-section{background:#16213e;border-radius:10px;padding:20px;margin-top:20px}"
".ai-section h2{color:#e94560;margin-bottom:15px}"
".chat-box{background:#1a1a2e;border-radius:8px;padding:15px;min-height:150px;max-height:400px;overflow-y:auto;margin-bottom:15px;font-size:14px;line-height:1.6}"
".chat-msg{margin-bottom:12px;padding:10px 14px;border-radius:8px;max-width:90%;word-wrap:break-word}"
".chat-msg.user{background:#0f3460;color:#eee;margin-left:auto;text-align:right}"
".chat-msg.ai{background:#16213e;color:#ccc;border-left:3px solid #e94560}"
".chat-msg .role{font-size:11px;color:#888;margin-bottom:4px}"
".chat-input-row{display:flex;gap:10px}"
".chat-input{flex:1;padding:12px;border:none;border-radius:8px;background:#1a1a2e;color:#eee;font-size:14px;outline:none}"
".chat-input:focus{box-shadow:0 0 0 2px #e94560}"
".chat-send{padding:12px 20px;border:none;border-radius:8px;background:#e94560;color:#fff;font-size:14px;cursor:pointer;white-space:nowrap}"
".chat-send:hover{opacity:0.8}"
".chat-send:disabled{opacity:0.5;cursor:not-allowed}"
".typing{color:#e94560;font-style:italic}"
"</style>"
"</head><body>"
"<div class='container'>"
"<h1>ESP32-S3 Environmental Monitor</h1>"
"<div class='status'>"
"<span>Status: <span id='status' class='offline'>OFFLINE</span></span>"
"<span id='time'></span>"
"</div>"
"<div class='grid'>"
"<div class='card'><h3>TEMPERATURE</h3><span class='value' id='temp'>--</span><span class='unit'>°C</span></div>"
"<div class='card'><h3>HUMIDITY</h3><span class='value' id='humi'>--</span><span class='unit'>%</span></div>"
"<div class='card'><h3>CO2</h3><span class='value' id='co2'>--</span><span class='unit'>ppm</span></div>"
"<div class='card'><h3>VOC</h3><span class='value' id='voc'>--</span><span class='unit'>ppb</span></div>"
"<div class='card'><h3>PRESSURE</h3><span class='value' id='pres'>--</span><span class='unit'>hPa</span></div>"
"<div class='card'><h3>LIGHT</h3><span class='value' id='lux'>--</span><span class='unit'>Lux</span></div>"
"<div class='card'><h3>WIND</h3><span class='value' id='wind'>--</span><span class='unit'>m/s</span></div>"
"<div class='card'><h3>GPS</h3><span class='value' id='gps' style='font-size:16px'>--</span></div>"
"</div>"
"<div class='ctrl-section'>"
"<h2>GPIO Control</h2>"
"<div class='ctrl-row'>"
"<button class='ctrl-btn on' onclick='sendCtrl(0,1,1)'>RELAY1 ON</button>"
"<button class='ctrl-btn off' onclick='sendCtrl(0,1,0)'>RELAY1 OFF</button>"
"</div>"
"<div class='ctrl-row'>"
"<button class='ctrl-btn on' onclick='sendCtrl(0,2,1)'>RELAY2 ON</button>"
"<button class='ctrl-btn off' onclick='sendCtrl(0,2,0)'>RELAY2 OFF</button>"
"</div>"
"<div class='ctrl-row'>"
"<button class='ctrl-btn on' onclick='sendCtrl(0,3,1)'>FAN ON</button>"
"<button class='ctrl-btn off' onclick='sendCtrl(0,3,0)'>FAN OFF</button>"
"</div>"
"<div class='ctrl-row'>"
"<button class='ctrl-btn on' onclick='sendCtrl(0,4,1)'>LED ON</button>"
"<button class='ctrl-btn off' onclick='sendCtrl(0,4,0)'>LED OFF</button>"
"</div>"
"<div class='ai-section'>"
"<h2>DeepSeek AI Assistant</h2>"
"<div class='chat-box' id='chatBox'>"
"<div class='chat-msg ai'><div class='role'>AI</div>你好！我是DeepSeek AI助手，可以回答你关于环境数据的问题，也可以进行通用对话。试试问我「当前温度是多少？」吧！</div>"
"</div>"
"<div class='chat-input-row'>"
"<input class='chat-input' id='chatInput' placeholder='输入你的问题...' onkeydown='if(event.key===\"Enter\")sendChat()'>"
"<button class='chat-send' id='chatSendBtn' onclick='sendChat()'>发送</button>"
"</div>"
"</div>"
"</div>"
"</div>"
"<script>"
"function updateData(){"
"fetch('/api/data').then(r=>r.json()).then(d=>{"
"document.getElementById('status').textContent='ONLINE';"
"document.getElementById('status').className='online';"
"document.getElementById('temp').textContent=d.temperature.toFixed(1);"
"document.getElementById('humi').textContent=d.humidity.toFixed(1);"
"document.getElementById('co2').textContent=d.eco2;"
"document.getElementById('voc').textContent=d.tvoc;"
"document.getElementById('pres').textContent=d.pressure;"
"document.getElementById('lux').textContent=d.lux;"
"document.getElementById('wind').textContent=d.wind.toFixed(3);"
"if(d.latitude!==0&&d.longitude!==0){"
"document.getElementById('gps').textContent=d.latitude.toFixed(4)+', '+d.longitude.toFixed(4);"
"}else{document.getElementById('gps').textContent='No Fix';}"
"}).catch(()=>{"
"document.getElementById('status').textContent='OFFLINE';"
"document.getElementById('status').className='offline';"
"});"
"document.getElementById('time').textContent=new Date().toLocaleTimeString();"
"}"
"setInterval(updateData,1000);updateData();"
"function sendCtrl(g,p,a){"
"fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},"
"body:JSON.stringify({group:g,pin:p,action:a})}).then(r=>r.json()).then(d=>{"
"alert(d.message);"
"});"
"}"
"function sendChat(){"
"var inp=document.getElementById('chatInput');"
"var q=inp.value.trim();if(!q)return;"
"var box=document.getElementById('chatBox');"
"var btn=document.getElementById('chatSendBtn');"
"box.innerHTML+='<div class=\"chat-msg user\"><div class=\"role\">You</div>'+q+'</div>';"
"box.innerHTML+='<div class=\"chat-msg ai typing\" id=\"typing\"><div class=\"role\">AI</div>思考中...</div>';"
"box.scrollTop=box.scrollHeight;"
"inp.value='';btn.disabled=true;"
"fetch('/api/deepseek',{method:'POST',headers:{'Content-Type':'application/json'},"
"body:JSON.stringify({question:q})}).then(r=>r.json()).then(d=>{"
"var t=document.getElementById('typing');"
"if(t)t.outerHTML='<div class=\"chat-msg ai\"><div class=\"role\">AI</div>'+d.reply+'</div>';"
"box.scrollTop=box.scrollHeight;"
"btn.disabled=false;inp.focus();"
"}).catch(e=>{"
"var t=document.getElementById('typing');"
"if(t)t.outerHTML='<div class=\"chat-msg ai\"><div class=\"role\">AI</div>请求失败，请重试</div>';"
"btn.disabled=false;"
"});"
"}"
"</script>"
"</body></html>";

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, index_html, strlen(index_html));
}

static esp_err_t api_data_handler(httpd_req_t *req)
{
    char json[320];
    char time_buf[32] = "";
    bool time_ready = time_sync_is_ready();
    uint32_t timestamp = time_ready ? time_sync_unix() : 0;

    if (time_ready) {
        time_sync_format(time_buf, sizeof(time_buf));
    }

    snprintf(json, sizeof(json),
        "{\"temperature\":%.1f,\"humidity\":%.1f,\"pressure\":%d,"
        "\"eco2\":%d,\"tvoc\":%d,\"lux\":%d,\"wind\":%.3f,"
        "\"latitude\":%.6f,\"longitude\":%.6f,"
        "\"timestamp\":%lu,\"timeReady\":%s,\"time\":\"%s\"}",
        g_sensor_data.temperature / 100.0,
        g_sensor_data.humidity / 100.0,
        g_sensor_data.pressure,
        g_sensor_data.eco2,
        g_sensor_data.tvoc,
        g_sensor_data.lux,
        g_sensor_data.wind / 1000.0,
        g_sensor_data.latitude / 10000.0,
        g_sensor_data.longitude / 10000.0,
        (unsigned long)timestamp,
        time_ready ? "true" : "false",
        time_buf);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, json, strlen(json));
}

static esp_err_t api_control_handler(httpd_req_t *req)
{
    char buf[128];
    int ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (ret <= 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    buf[ret] = '\0';

    uint8_t group = 0, pin = 0, action = 0;
    char *p = strstr(buf, "\"group\"");
    if (p) group = atoi(p + 7);
    p = strstr(buf, "\"pin\"");
    if (p) pin = atoi(p + 5);
    p = strstr(buf, "\"action\"");
    if (p) action = atoi(p + 8);

    uint8_t frame[16];
    uint16_t frame_len;
    uint8_t sys_ctrl = (group == 0) ? device_to_system_ctrl(pin, action ? 1 : 0) : 0;
    if (sys_ctrl != 0) {
        protocol_build_system_ctrl_frame(frame, &frame_len, sys_ctrl);
        uart_bridge_send(frame, frame_len);
        asrpro_send_ctrl_notification(sys_ctrl);
        ESP_LOGI(TAG, "Device control: device=%d action=%d sys=0x%02X", pin, action, sys_ctrl);
    } else {
        GpioControl_t ctrl = {
            .gpio_group = group,
            .gpio_pin = pin,
            .action = action
        };
        protocol_build_control_frame(frame, &frame_len, &ctrl);
        uart_bridge_send(frame, frame_len);
        ESP_LOGI(TAG, "GPIO control: group=%d pin=%d action=%d", group, pin, action);
    }

    char resp[64];
    snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"message\":\"GPIO %d.%d -> %s\"}",
             group, pin, action ? "ON" : "OFF");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, resp, strlen(resp));
}

// ---------- DeepSeek AI Chat 端点 ----------
static esp_err_t api_deepseek_handler(httpd_req_t *req)
{
    char *body = receive_json_body(req, 2048);
    cJSON *request = body ? cJSON_Parse(body) : NULL;
    cJSON *question = request ? cJSON_GetObjectItemCaseSensitive(request, "question") : NULL;
    cJSON *response = cJSON_CreateObject();
    if (!body || !request || !cJSON_IsString(question) || !question->valuestring || !question->valuestring[0]) {
        cJSON_AddBoolToObject(response, "ok", false);
        cJSON_AddStringToObject(response, "reply", "请求格式错误，需要非空 question");
        free(body);
        cJSON_Delete(request);
        esp_err_t result = send_json_object(req, response, "400 Bad Request");
        cJSON_Delete(response);
        return result;
    }

    char *ai_reply = calloc(1, DEEPSEEK_RESP_BUF);
    bool ok = ai_reply && deepseek_chat(question->valuestring, &g_sensor_data,
                                        ai_reply, DEEPSEEK_RESP_BUF);
    if (!ai_reply) {
        ai_reply = strdup("ESP32内存不足，无法执行AI请求");
    }

    if (ok && ai_reply && ai_reply[0]) {
        send_ai_text_to_stm32(ai_reply);
        tcp_server_broadcast_ai_text(ai_reply);
        tcp_server_broadcast_ai_status(0, 0);
    } else {
        tcp_server_broadcast_ai_status(3, 0);
    }

    cJSON_AddBoolToObject(response, "ok", ok);
    cJSON_AddStringToObject(response, "reply", ai_reply ? ai_reply : "DeepSeek请求失败");
    cJSON_AddStringToObject(response, "model", DEEPSEEK_MODEL);
    esp_err_t result = send_json_object(req, response, ok ? NULL : "502 Bad Gateway");
    free(ai_reply);
    free(body);
    cJSON_Delete(request);
    cJSON_Delete(response);
    return result;
}

static esp_err_t api_deepseek_config_handler(httpd_req_t *req)
{
    char *body = receive_json_body(req, 512);
    cJSON *request = body ? cJSON_Parse(body) : NULL;
    cJSON *api_key = request ? cJSON_GetObjectItemCaseSensitive(request, "apiKey") : NULL;
    bool ok = cJSON_IsString(api_key) && api_key->valuestring &&
              deepseek_set_api_key(api_key->valuestring);
    cJSON *response = cJSON_CreateObject();
    cJSON_AddBoolToObject(response, "ok", ok);
    cJSON_AddBoolToObject(response, "configured", deepseek_api_key_is_configured());
    if (!ok) cJSON_AddStringToObject(response, "error", "密钥格式无效或NVS保存失败");
    esp_err_t result = send_json_object(req, response, ok ? NULL : "400 Bad Request");
    free(body);
    cJSON_Delete(request);
    cJSON_Delete(response);
    return result;
}

static void start_webserver(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.stack_size = 8192;

    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t uri_index = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = index_handler,
        };
        httpd_register_uri_handler(server, &uri_index);

        httpd_uri_t uri_data = {
            .uri = "/api/data",
            .method = HTTP_GET,
            .handler = api_data_handler,
        };
        httpd_register_uri_handler(server, &uri_data);

        httpd_uri_t uri_ctrl = {
            .uri = "/api/control",
            .method = HTTP_POST,
            .handler = api_control_handler,
        };
        httpd_register_uri_handler(server, &uri_ctrl);

        httpd_uri_t uri_deepseek = {
            .uri = "/api/deepseek",
            .method = HTTP_POST,
            .handler = api_deepseek_handler,
        };
        httpd_register_uri_handler(server, &uri_deepseek);

        httpd_uri_t uri_deepseek_config = {
            .uri = "/api/deepseek/config",
            .method = HTTP_POST,
            .handler = api_deepseek_config_handler,
        };
        httpd_register_uri_handler(server, &uri_deepseek_config);

        ESP_LOGI(TAG, "HTTP server started on port 80");
    }
}

void http_server_init(void)
{
    start_webserver();
}
