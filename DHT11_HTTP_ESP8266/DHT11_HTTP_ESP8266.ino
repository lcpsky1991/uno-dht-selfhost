/*
 * ============================================================================
 *  Arduino UNO R3 + ESP-01S(AT 固件) + DHT11 → 自建服务器 HTTP POST
 * ----------------------------------------------------------------------------
 *  【不用涂鸦 PID、不用 IoT 平台、不用配网 App、不用 SDK】
 *
 *  为什么必须换掉 WBR3 那块通信板：
 *    TYDE5-WBR3-MCU-1 上的 WBR3 烧的是涂鸦「通用串口固件」，UART 只认
 *    0x55AA 涂鸦协议，DP 数据被固件固定封装成 MQTT 发往涂鸦云，
 *    【没有开放自定义服务器地址 / 透明传输通道】。所以用这块板无法直连
 *    自建服务器。要脱离涂鸦云只能刷第三方固件（OpenBeken / LibreTiny /
 *    CloudCutter），需拆焊模组、接 UART2(PA15/PA16)、拉 PA00 进下载模式，
 *    且会覆盖涂鸦授权凭证、通常不可逆 —— 不推荐。
 *    本工程改用 ESP-01S 作 WiFi 通道，整条链路完全自主。
 *
 *  方案来源：工作区里已跑通的老例程
 *    DS18B20/18B20-display/wifidh11/wifidh11.ino
 *    （WiFiEsp + SoftwareSerial D6/D7 + DHT11 D2 + POST 192.168.0.197:8080/env/params）
 *  本工程修掉老例程的几个隐患：
 *    - Content-Type 写成 x-www-form-urlencoded 却发 JSON → 改 application/json
 *    - 大量 String 拼接，UNO 只有 2KB SRAM，长期运行易碎片化 → 改 F() + 栈数组
 *    - 依赖 Adafruit DHT + Unified Sensor 两个库 → 改内置带超时单总线驱动
 *    - 保持长连接 + reconnect() 里 while 死等 → 改每次短连接 + millis 超时
 *    - 传感器读失败没有处理 → 明确报错误码，绝不上报无效数据
 *
 *  ---------------------------------------------------------------------------
 *  接线
 *    DHT11 模块（面对丝印左→右）：S → UNO D2，+ → UNO 5V，- → UNO GND
 *        ⚠ 中间那根是电源不是地；模块已板载上拉，无需外接 10K
 *    ESP-01S → UNO：
 *        ESP TX      → UNO D7   (SoftwareSerial RX)
 *        ESP RX      ← UNO D6   (SoftwareSerial TX)  ← 必须经电平转换/分压
 *        ESP VCC     → 外部 3.3V（见下）
 *        ESP GND     → UNO GND（必须共地）
 *        ESP EN/CH_PD → 3.3V（运行模式）
 *        ESP GPIO0    → 3.3V（运行模式；烧 AT 固件时才拉低）
 *    ⚠ 供电坑：ESP-01S TX 峰值约 300mA，UNO 板载 3V3 带不动，
 *      必须外接 3.3V LDO（如 AMS1117-3.3 模块）并共地；
 *      若用的是带 LDO + 电平转换的 ESP-01 转接板，直接给转接板供 5V 即可。
 *    ⚠ 电平坑：ESP8266 是 3.3V 器件，UNO D6 是 5V，直连 ESP RX 有风险；
 *      用 1K+2K 分压（5V→3.3V）或逻辑电平转换模块。
 *      ESP TX→UNO D7 是 3.3V→5V，UNO 可识别高电平，一般可直连。
 *    ⚠ D0/D1 (Serial) 现在完全解放，可以随便开串口监视器看日志 ——
 *      这是相对涂鸦方案最大的好处（涂鸦 SDK 会独占 Serial，禁止 print）。
 *
 *  前置条件：ESP-01S 必须烧 AT 固件、波特率 9600（软串口在 115200 不可靠）。
 *    WiFiEsp v2.2.2 要求 AT version ≥0.25 / SDK ≥1.1.1。
 *    验证：USB-TTL 接 ESP，发 AT 应回 OK；AT+GMR 看版本；AT+CIPSTATUS 有响应。
 *    若此前给 ESP-01S 烧过 Arduino 程序（如本工作区 esp8266-1s.ino），
 *    AT 固件已被覆盖，需用 esptool / 乐鑫烧录工具重烧 AT 固件才能跑本工程。
 *
 *  服务器接口（按老例程配置，改配置区即可对接你自己的后端）：
 *    POST http://192.168.0.197:8080/env/params
 *    Content-Type: application/json
 *    Body: {"temperature":"25","humidity":"55"}
 *    DHT11 只有整数分辨率；要 0.1 精度请换 DHT22 / SHT30（驱动需相应改）。
 *
 *  依赖：仅 WiFiEsp 一个第三方库（已装到 sketchbook/libraries/WiFiEsp）。
 *    SoftwareSerial 属 AVR 核心自带，无需安装；不再需要 Adafruit 任何库。
 *
 *  验证：串口监视器 9600
 *    [ESP] module OK → [WIFI] connected → 每 60s 一条 [DHT] T=.. H=..
 *    → [HTTP] HTTP/1.1 200 OK → 服务器端看到记录
 *    D13：成功闪 1 下，HTTP 失败闪 3 下，传感器读失败闪 2 下
 * ============================================================================
 */

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <WiFiEsp.h>

/* ==================== ① 配置区：按实际环境改这里 ==================== */
#define WIFI_SSID   "Tenda_18B210"        /* 沿用老例程，按实际改 */
#define WIFI_PASS   "YOUR_WIFI_PASSWORD" /* ← 填你自己的 WiFi 密码 */
#define SERVER_HOST "192.168.0.197"       /* 自建服务器 IP / 域名 */
#define SERVER_PORT 8080
#define HTTP_PATH   "/env/params"

#define SAMPLE_INTERVAL_MS 60000UL       /* 上报周期；调试可改 10000UL */
#define HTTP_TIMEOUT_MS    5000UL        /* 等 HTTP 响应上限，防止死等 */
#define WIFI_RETRY         3

/* ==================== ② 引脚 ==================== */
#define ESP_RX_PIN   7    /* UNO D7 <- ESP-01S TX */
#define ESP_TX_PIN   6    /* UNO D6 -> ESP-01S RX（需电平转换） */
#define DHT_DATA_PIN 2    /* DHT11 模块 S 脚 */
#define LED_PIN      13

SoftwareSerial espSerial(ESP_RX_PIN, ESP_TX_PIN);
WiFiEspClient  client;

/* ==========================================================================
 *  内置 DHT11 单总线驱动（零第三方库依赖）
 *  所有等待都带 micros() 超时，S 线没接 / 供电接反也不会死循环卡住。
 *  返回 0=成功；1=起始信号失败；2=响应超时；3=数据位超时；4=校验和错
 * ========================================================================== */
static uint8_t dht_buf[5];

static bool dht_wait_leave(uint8_t level, unsigned long timeout_us)
{
  unsigned long t0 = micros();
  while (digitalRead(DHT_DATA_PIN) == level) {
    if (micros() - t0 > timeout_us) return false;
  }
  return true;
}

static uint8_t dht11_read(int &t, int &h)
{
  for (uint8_t i = 0; i < 5; i++) dht_buf[i] = 0;

  pinMode(DHT_DATA_PIN, OUTPUT);
  digitalWrite(DHT_DATA_PIN, LOW);      /* 主机起始信号：拉低 ≥18ms */
  delay(20);
  digitalWrite(DHT_DATA_PIN, HIGH);
  delayMicroseconds(40);
  pinMode(DHT_DATA_PIN, INPUT_PULLUP);

  if (!dht_wait_leave(HIGH, 200)) return 1;
  if (!dht_wait_leave(LOW,  200)) return 2;
  if (!dht_wait_leave(HIGH, 200)) return 2;

  for (uint8_t i = 0; i < 40; i++) {
    if (!dht_wait_leave(LOW, 100)) return 3;
    unsigned long t0 = micros();
    if (!dht_wait_leave(HIGH, 150)) return 3;
    unsigned long high_us = micros() - t0;
    dht_buf[i >> 3] <<= 1;
    if (high_us > 40) dht_buf[i >> 3] |= 1;
  }

  pinMode(DHT_DATA_PIN, OUTPUT);
  digitalWrite(DHT_DATA_PIN, HIGH);      /* 释放总线 */

  uint8_t sum = dht_buf[0] + dht_buf[1] + dht_buf[2] + dht_buf[3];
  if (sum != dht_buf[4]) return 4;

  h = dht_buf[0];
  t = dht_buf[2];
  return 0;
}

/* ==================== 全局状态 ==================== */
static bool            g_first_run   = true;
static unsigned long    g_last_sample = 0;
static int             g_last_t = 0, g_last_h = 0;
static bool            g_has_sample = false;

static void led_pulse(uint8_t times)
{
  for (uint8_t i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(80);
    digitalWrite(LED_PIN, LOW);
    if (i + 1 < times) delay(120);
  }
}

/* 检查/恢复 WiFi；不在失败时死等 */
static bool ensure_wifi()
{
  if (WiFi.status() == WL_CONNECTED) return true;

  Serial.println(F("[WIFI] reconnecting..."));
  for (uint8_t i = 0; i < WIFI_RETRY; i++) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    if (WiFi.status() == WL_CONNECTED) {
      Serial.print(F("[WIFI] connected, IP: "));
      Serial.println(WiFi.localIP());
      return true;
    }
  }
  Serial.println(F("[WIFI] FAILED"));
  return false;
}

/* 一次 POST：短连接 + 超时保护 + 读响应首行 */
static bool post_env(int t, int h)
{
  if (!ensure_wifi()) return false;

  client.stop();
  if (!client.connect(SERVER_HOST, SERVER_PORT)) {
    Serial.println(F("[HTTP] connect failed"));
    return false;
  }

  char body[64];
  snprintf_P(body, sizeof(body),
             PSTR("{\"temperature\":\"%d\",\"humidity\":\"%d\"}"), t, h);

  client.print(F("POST "));
  client.print(HTTP_PATH);
  client.println(F(" HTTP/1.1"));
  client.print(F("Host: "));
  client.print(SERVER_HOST);
  client.print(F(":"));
  client.println(SERVER_PORT);
  client.println(F("Content-Type: application/json"));
  client.print(F("Content-Length: "));
  client.println((int)strlen(body));
  client.println(F("Connection: close"));
  client.println();
  client.print(body);

  /* 只等响应首行，避免把服务器整个响应体读进 UNO 的小缓冲区 */
  char line[64];
  int  n = 0;
  bool got = false;
  unsigned long t0 = millis();
  while (millis() - t0 < HTTP_TIMEOUT_MS) {
    if (client.available()) {
      char c = client.read();
      if (c == '\n') { got = true; break; }
      if (c != '\r' && n < (int)sizeof(line) - 1) line[n++] = c;
    }
  }
  line[n] = '\0';

  if (!got) {
    Serial.println(F("[HTTP] no response (timeout)"));
    client.stop();
    return false;
  }

  Serial.print(F("[HTTP] "));
  Serial.println(line);

  bool ok = (strstr(line, " 200") != NULL ||
             strstr(line, " 201") != NULL ||
             strstr(line, " 204") != NULL);
  if (!ok) Serial.println(F("[HTTP] non-2xx status"));

  client.stop();
  return ok;
}

void setup()
{
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(DHT_DATA_PIN, INPUT_PULLUP);

  Serial.begin(9600);
  delay(200);
  Serial.println(F("=== DHT11 -> HTTP (no Tuya PID) ==="));
  Serial.print(F("[CFG] server: "));
  Serial.print(SERVER_HOST);
  Serial.print(F(":"));
  Serial.print(SERVER_PORT);
  Serial.println(HTTP_PATH);

  /* WiFiEsp 的 init() 只接管 Stream，波特率由软串口自己设，必须是 9600 */
  espSerial.begin(9600);
  WiFi.init(&espSerial);

  if (WiFi.status() == WL_NO_SHIELD) {
    Serial.println(F("[ESP] module not responding"));
    Serial.println(F("  check: AT firmware @9600 / 3.3V supply / D6-D7 crossed / common GND"));
  } else {
    Serial.println(F("[ESP] module OK"));
  }

  if (ensure_wifi()) led_pulse(1);
}

void loop()
{
  if (g_first_run || (millis() - g_last_sample >= SAMPLE_INTERVAL_MS)) {
    g_first_run = false;
    g_last_sample = millis();

    int t = 0, h = 0;
    uint8_t err = dht11_read(t, h);
    if (err != 0) {
      Serial.print(F("[DHT] ERR "));
      Serial.println(err);
      led_pulse(2);            /* 读失败：沿用上次有效值，但本次不上报 */
      return;
    }

    if (t < -40 || t > 80 || h < 0 || h > 100) {
      Serial.println(F("[DHT] out of range, discarded"));
      led_pulse(2);
      return;
    }

    g_has_sample = true;
    g_last_t = t;
    g_last_h = h;
    Serial.print(F("[DHT] T="));
    Serial.print(t);
    Serial.print(F("C  H="));
    Serial.print(h);
    Serial.println(F("%"));

    if (post_env(t, h)) led_pulse(1);
    else                led_pulse(3);
  }
}

/* ==========================================================================
 *  排错速查
 *   · [ESP] module not responding → AT 固件没烧 / 波特率不是 9600 /
 *     D6-D7 接反 / 3.3V 供电不足（用外部 LDO，别用 UNO 板载 3V3）/ 没共地 /
 *     EN 与 GPIO0 没拉到 3.3V
 *   · [WIFI] FAILED               → SSID/密码错、路由器只有 5G（ESP-01S 只支持 2.4G）
 *   · [HTTP] connect failed        → 服务器 IP/端口错、防火墙、服务器没起、
 *     UNO 与服务器不在同一网段
 *   · [HTTP] non-2xx / 404         → 接口路径不对，按后端实际改 HTTP_PATH
 *   · [HTTP] no response           → 服务端没回 HTTP/1.1 首行（可能不是 HTTP 服务，
 *     而是裸 TCP socket）；本工程发标准 HTTP，裸 TCP 请改回 client.println 纯文本
 *   · [DHT] ERR 1/2/3/4            → 1=S线/供电、2=模块没上电、3=接触不良、4=校验错
 *   · 数值末位恒为整数             → DHT11 分辨率只有 1℃ / 1%RH，正常
 *   · 编译报 WiFiEsp.h 找不到      → 完全退出 Arduino IDE 再重开（1.8.x 启动才扫库）
 * ========================================================================== */
