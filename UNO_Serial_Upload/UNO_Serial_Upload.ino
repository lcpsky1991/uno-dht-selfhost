/*
 * ============================================================================
 *  Arduino UNO R3 + DHT11 → USB 串口 → 电脑脚本 → 自建服务器
 * ----------------------------------------------------------------------------
 *  【零额外硬件、零第三方库、零 PID、零配网】
 *
 *  为什么走串口：UNO R3 (ATmega328P) 本身没有任何网络接口，既没有 WiFi
 *  也没有以太网 MAC。「数据上传」必须借一条通道，本方案把 USB 虚拟串口
 *  当作数据通道，由电脑上的 upload_bridge.py 负责 HTTP POST。
 *  优点：今天就能跑通、Serial 随便打日志、服务器接口改起来只动 Python；
 *  代价：设备必须一直连着电脑（USB 线同时供电 + 传数据）。
 *
 *  想要「脱机独立运行」，见文件末尾「三条通道对照」：加 ESP-01S 或
 *  用回 WBR3 涂鸦板，二选一，工程都已备好。
 *
 *  ---------------------------------------------------------------------------
 *  接线（DHT11 蓝色三针模块，面对丝印从左到右）
 *      S  ->  UNO D2      DATA
 *      +  ->  UNO 5V      ← 中间是电源，不是地！接反会烧传感器
 *      -  ->  UNO GND
 *      D7 ->  轻触按键 -> GND（可选；按下立即额外采一次，方便调试）
 *      D13(L) 板载 LED：成功闪 1 下，读取失败闪 2 下
 *    模块已板载上拉电阻与滤波电容，不要再外接 10K。
 *
 *  ⚠ 必须拔下 WBR3 / 任何占用 D0(RX) D1(TX) 的通信板。
 *     这两个脚同时是 USB 下载口和本程序的输出口，被模组强驱会：
 *       - 上传报 avrdude: stk500_getsync() ... not in sync: resp=0x00
 *       - 串口监视器一个字都收不到
 *
 *  ---------------------------------------------------------------------------
 *  串口协议（9600 8N1，每 60 秒一行）—— v2.0 起改为 0.1 精度
 *      DATA2,<seq>,<temp_x10>,<hum_x10>,<sum>
 *      例：DATA2,12,204,152,112    sum = (12+204+152) & 0xFF
 *      temp_x10 / hum_x10 是「放大 10 倍」的整数：204 = 20.4℃、152 = 15.2%
 *      DHT11 只有整度分辨率，所以末位恒为 0（20.0℃）；换 DHT22 后就是真 0.1
 *      # 开头的行是日志/提示，电脑端应忽略；非 DATA2 行一律忽略。
 *      读传感器失败时输出 #ERR,<code>，绝不输出无效读数。
 *      （v1 旧固件用 DATA,<seq>,<t>,<h>,<sum> 纯整数，桥接仍兼容，可回退）
 *
 *  错误码：1 起始信号失败 / 2 响应超时 / 3 数据位超时 / 4 校验和错
 *          5 全零帧（S 线悬空/传感器半死）/ 6 超量程
 *      → 多为 S 线没接、供电接反、模块没上电或杜邦线松动。
 *
 *  ---------------------------------------------------------------------------
 *  操作步骤
 *    1. Arduino IDE：工具 → 开发板 = Arduino Uno，端口 = 实际 COM（本机为 COM5）
 *    2. 点「上传」（上传期间串口监视器必须关闭，否则 COM 被占用）
 *    3. 关闭 Arduino IDE 的串口监视器（一个 COM 只能被一个程序打开）
 *    4. 电脑命令行运行：python upload_bridge.py --dry-run    ← 先看数据有没有来
 *    5. 确认服务器已启动、IP 可达，再运行：python upload_bridge.py
 *
 *  调试时把 SAMPLE_INTERVAL_MS 改成 5000UL，可 5 秒出一条，验证完改回 60000UL。
 *  传感器型号用下面的 DHT_MODEL_DHT22 切换，位时序两者完全一致，
 *  改一个宏重烧即可，上报协议和桥接代码都不用动。
 *
 *  ---------------------------------------------------------------------------
 *  三条通道对照（UNO R3 上传数据的全部可行方式）
 *    A. USB 串口 + PC 桥接  ← 本工程。零硬件、零库、零 PID；需电脑常开。
 *    B. ESP-01S(AT 固件) + WiFiEsp
 *       工程：H:\硬件开发\DHT11_HTTP_ESP8266\DHT11_HTTP_ESP8266.ino
 *       设备独立联网，POST 到自建服务器；需 3.3V LDO、电平转换、AT 固件。
 *    C. WBR3 涂鸦通信板
 *       工程：H:\硬件开发\TuyaWBR3_DHT\TuyaWBR3_DHT.ino
 *       上传到涂鸦云（不是自建服务器）；需 PID + 平台 DP 定义 + App 配网，
 *       且 Serial 被 SDK 独占、烧录要拔板。
 *  ❌ 不存在「UNO R3 自己直接上网」的做法，必须外接上述之一。
 * ============================================================================
 */

#include <Arduino.h>          /* IDE 会自动注入；显式写出便于离线编译验证 */

#define BAUD                9600
#define DHT_PIN             2
#define KEY_PIN             7
#define LED_PIN             13
#define SAMPLE_INTERVAL_MS   60000UL   /* 上报周期；调试可改 5000UL */

/* ── 传感器型号 ──────────────────────────────────────────────────────────
 * 0 = DHT11（当前接线）      1 = DHT22 / AM2302（换硬件后改成 1 重烧）
 * 两者位时序完全相同（50us 低 + 26~28us 高 = 0，70us 高 = 1），
 * 只是 5 个字节的含义不同：
 *   DHT11: b0 湿度整数  b1 湿度小数(恒 0)  b2 温度整数  b3 温度小数(恒 0)
 *   DHT22: (b0<<8|b1) = 湿度×10；(b2<<8|b3) 低 15 位 = 温度×10，b2 的 bit7 = 负号
 * 无论哪种，最终都换算成 ×10 的整数上报，协议保持一致。
 */
#define DHT_MODEL_DHT22     0

static uint8_t dht_buf[5];
static unsigned long g_seq = 0;

/* 等待引脚离开 level 电平，带超时。接错线也不会死循环卡住 */
static bool wait_leave(uint8_t level, unsigned long timeout_us)
{
  unsigned long t0 = micros();
  while (digitalRead(DHT_PIN) == level) {
    if (micros() - t0 > timeout_us) return false;
  }
  return true;
}

/* 返回 0=成功；1=起始信号失败；2=响应超时；3=数据位超时；
   4=校验和错；5=全零帧；6=超量程。
   成功时把温度/湿度写进 t10 / h10，单位是「放大 10 倍」 */
static uint8_t read_dht(int &t10, int &h10)
{
  for (uint8_t i = 0; i < 5; i++) dht_buf[i] = 0;

  pinMode(DHT_PIN, OUTPUT);
  digitalWrite(DHT_PIN, LOW);
  delay(20);                         /* 主机起始信号：拉低 ≥18ms */
  digitalWrite(DHT_PIN, HIGH);
  delayMicroseconds(40);
  pinMode(DHT_PIN, INPUT_PULLUP);     /* 模块已板上拉，内部上拉再兜一层 */

  if (!wait_leave(HIGH, 200)) return 1;
  if (!wait_leave(LOW,  200)) return 2;
  if (!wait_leave(HIGH, 200)) return 2;

  /* 40 bit：50us 低 + (26~28us 高 = 0 / 70us 高 = 1) */
  for (uint8_t i = 0; i < 40; i++) {
    if (!wait_leave(LOW, 100)) return 3;
    unsigned long t0 = micros();
    if (!wait_leave(HIGH, 150)) return 3;
    unsigned long high_us = micros() - t0;
    dht_buf[i >> 3] <<= 1;
    if (high_us > 40) dht_buf[i >> 3] |= 1;
  }

  pinMode(DHT_PIN, OUTPUT);
  digitalWrite(DHT_PIN, HIGH);        /* 释放总线 */

  /* 全零帧必须先挡：40 bit 全 0 时校验和 0 == 0 也会「通过」，
     但那是 S 线悬空 / 传感器半死的假帧，绝不能当 0℃/0% 上传 */
  if (dht_buf[0] == 0 && dht_buf[1] == 0 &&
      dht_buf[2] == 0 && dht_buf[3] == 0)
    return 5;

  if ((uint8_t)(dht_buf[0] + dht_buf[1] + dht_buf[2] + dht_buf[3]) != dht_buf[4])
    return 4;

#if DHT_MODEL_DHT22
  h10 = ((int)dht_buf[0] << 8) | dht_buf[1];
  int raw = (((int)dht_buf[2] & 0x7F) << 8) | dht_buf[3];
  t10 = (dht_buf[2] & 0x80) ? -raw : raw;
#else
  h10 = (int)dht_buf[0] * 10;         /* DHT11 只有整度，末位补 0 */
  t10 = (int)dht_buf[2] * 10;
#endif

  if (t10 < -400 || t10 > 800 || h10 < 0 || h10 > 1000) return 6;
  return 0;
}

static void blink(uint8_t times)
{
  for (uint8_t i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(70);
    digitalWrite(LED_PIN, LOW);
    delay(120);
  }
}

static void sample_and_emit()
{
  int t10 = 0, h10 = 0;
  uint8_t err = read_dht(t10, h10);
  if (err) {
    Serial.print(F("#ERR,"));
    Serial.println(err);
    blink(2);
    return;                          /* 绝不上传无效读数 */
  }

  g_seq++;
  /* 校验和把「放大 10 倍」的数值一起算进去；t10 可能为负，& 0xFF 取低字节 */
  uint8_t sum = (uint8_t)((g_seq + (long)t10 + (long)h10) & 0xFF);
  Serial.print(F("DATA2,"));
  Serial.print(g_seq);
  Serial.print(F(","));
  Serial.print(t10);
  Serial.print(F(","));
  Serial.print(h10);
  Serial.print(F(","));
  Serial.println(sum);
  blink(1);
}

void setup()
{
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(KEY_PIN, INPUT_PULLUP);
  Serial.begin(BAUD);
  delay(300);

  Serial.println(F("# UNO R3 + DHT sensor serial upload"));
  Serial.println(F("# fw v2.0 | proto DATA2 (x10 units) | 9600 8N1"));
#if DHT_MODEL_DHT22
  Serial.println(F("# sensor: DHT22/AM2302 on D2"));
#else
  Serial.println(F("# sensor: DHT11 on D2"));
#endif
  Serial.println(F("# format: DATA2,<seq>,<temp_x10>,<hum_x10>,<sum>"));
  Serial.println(F("# remove any shield using D0/D1 before uploading"));

  sample_and_emit();                 /* 上电先出一条，便于立刻判断接线 */
}

void loop()
{
  /* D7 按键：下降沿触发一次额外采样，调试服务器时不用等 60 秒 */
  static bool key_prev = HIGH;
  bool key_now = digitalRead(KEY_PIN);
  if (key_prev == HIGH && key_now == LOW) {
    sample_and_emit();
    delay(200);                      /* 消抖 */
  }
  key_prev = key_now;

  static unsigned long last_sample = millis();
  if (millis() - last_sample >= SAMPLE_INTERVAL_MS) {
    last_sample = millis();
    sample_and_emit();
  }
}
