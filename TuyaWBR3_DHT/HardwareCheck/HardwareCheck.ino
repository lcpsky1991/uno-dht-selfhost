/*
 * ============================================================================
 *  硬件自检 ①：DHT11 三针接线 + 配网按键（零依赖，不用装任何库）
 * ----------------------------------------------------------------------------
 *  目的：烧涂鸦主工程之前，先把「传感器/按键/供电」这一段单独验证清楚。
 *        这样后面再出问题时，就只剩涂鸦协议和平台配置两类原因。
 *
 *  【烧录和运行都必须拔下 WBR3 通信板】
 *    D0/D1 同时是 USB 下载口和串口监视器。通信板插着会：
 *      - 上传报 avrdude: stk500_getsync() ... not in sync
 *      - 串口监视器一个字都收不到
 *
 *  接线核对（面对 DHT11 模块丝印，从左到右）：
 *      S  ->  UNO D2
 *      +  ->  UNO 5V      ← 中间是电源，不是地！接反会烧传感器
 *      -  ->  UNO GND
 *      D7 ->  轻触按键 -> GND（暂时没装按键可忽略这一条）
 *
 *  操作步骤：
 *    1. 拔下通信板，USB 连电脑，打开本文件，选 Arduino Uno + 对应端口，上传
 *    2. 打开串口监视器，波特率 9600
 *    3. 每 2 秒打印一行读数；对着传感器哈气，湿度应明显上升
 *    4. 按一下 D7 按键，应打印 "[KEY] pressed -> D7 OK"
 *
 *  结果判读：
 *    OK   T=25 C  H=55 %   DP1=250  DP2=550   → 接线正确，可以烧主工程
 *    ERR 1 start signal     → S 线没接 / 供电接反 / 模块没上电 / S 脚选错
 *    ERR 2 response timeout → 同上（本程序带超时保护，不会像裸例程那样死循环卡住）
 *    ERR 3 bit timeout      → S 线接触不良、杜邦线松动
 *    ERR 4 checksum         → 线太长、接触不良、供电不足；换短线重试
 *    读数恒 0 / 85          → 模块未就绪或损坏
 *
 *  注：DHT11 最快 1 秒出一次新值，本程序 2 秒一次，不会触发限速。
 *      DHT11 只有整数分辨率，末位恒定，属正常。
 *      若插的其实是 DHT22，校验和也能过但数值会明显不对（本程序按 DHT11 解析）。
 * ============================================================================
 */

#define DHT_PIN  2
#define KEY_PIN  7
#define LED_PIN  13

static uint8_t dht_buf[5];

/* 等待引脚离开 level 电平；超时返回 false。所有等待都带超时，接错线也不会卡死 */
static bool wait_leave(uint8_t level, unsigned long timeout_us)
{
  unsigned long t0 = micros();
  while (digitalRead(DHT_PIN) == level) {
    if (micros() - t0 > timeout_us) return false;
  }
  return true;
}

/* 返回 0=成功；1=起始信号失败；2=响应超时；3=数据位超时；4=校验和错 */
static uint8_t read_dht11(int &t, int &h)
{
  for (uint8_t i = 0; i < 5; i++) dht_buf[i] = 0;

  /* 主机起始信号：拉低 ≥18ms，再拉高 20~40us */
  pinMode(DHT_PIN, OUTPUT);
  digitalWrite(DHT_PIN, LOW);
  delay(20);
  digitalWrite(DHT_PIN, HIGH);
  delayMicroseconds(40);
  pinMode(DHT_PIN, INPUT_PULLUP);   /* 模块已板上拉，内部上拉再兜一层 */

  /* DHT 响应：约 80us 低 + 80us 高。切输入时可能已是低电平，两种时序都兼容 */
  if (!wait_leave(HIGH, 200)) return 1;   /* 等总线被 DHT 拉低 */
  if (!wait_leave(LOW,  200)) return 2;   /* 80us 响应低结束 */
  if (!wait_leave(HIGH, 200)) return 2;   /* 80us 响应高结束 */

  /* 40 bit：50us 低电平 + (26~28us 高 = 0 / 70us 高 = 1) */
  for (uint8_t i = 0; i < 40; i++) {
    if (!wait_leave(LOW, 100)) return 3;
    unsigned long t0 = micros();
    if (!wait_leave(HIGH, 150)) return 3;
    unsigned long high_us = micros() - t0;
    dht_buf[i >> 3] <<= 1;
    if (high_us > 40) dht_buf[i >> 3] |= 1;
  }

  pinMode(DHT_PIN, OUTPUT);
  digitalWrite(DHT_PIN, HIGH);   /* 释放总线 */

  uint8_t sum = dht_buf[0] + dht_buf[1] + dht_buf[2] + dht_buf[3];
  if (sum != dht_buf[4]) return 4;

  /* DHT11 帧：湿度整数 / 湿度小数 / 温度整数 / 温度小数 / 校验和 */
  h = dht_buf[0];
  t = dht_buf[2];
  return 0;
}

void setup()
{
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(KEY_PIN, INPUT_PULLUP);
  Serial.begin(9600);
  delay(300);

  Serial.println(F("=== HardwareCheck / DHT11 ==="));
  Serial.println(F("Wiring: S->D2   +->5V   --> GND  (middle pin is VCC!)"));
  Serial.println(F("Board: WBR3 shield MUST be removed."));
  Serial.println();
}

void loop()
{
  /* 按键：只在「从未按下变成按下」的那一瞬打印一次，避免刷屏 */
  static bool key_prev = HIGH;
  bool key_now = digitalRead(KEY_PIN);
  if (key_prev == HIGH && key_now == LOW) {
    Serial.println(F("[KEY] pressed -> D7 OK"));
    digitalWrite(LED_PIN, HIGH);
    delay(80);
    digitalWrite(LED_PIN, LOW);
  }
  key_prev = key_now;

  static unsigned long last_read = 0;
  if (millis() - last_read >= 2000UL) {
    last_read = millis();

    int t = 0, h = 0;
    uint8_t err = read_dht11(t, h);
    if (err == 0) {
      Serial.print(F("OK   T="));
      Serial.print(t);
      Serial.print(F(" C  H="));
      Serial.print(h);
      Serial.print(F(" %   DP1="));
      Serial.print((long)t * 10);       /* 对应主工程 DP_SCALE = 10 */
      Serial.print(F("  DP2="));
      Serial.println((long)h * 10);
      digitalWrite(LED_PIN, HIGH);
      delay(60);
      digitalWrite(LED_PIN, LOW);
    } else {
      Serial.print(F("ERR "));
      Serial.print(err);
      switch (err) {
        case 1: Serial.println(F(" start signal -> check S/+/- wiring & 5V")); break;
        case 2: Serial.println(F(" response timeout -> sensor not powered?")); break;
        case 3: Serial.println(F(" bit timeout -> loose S wire")); break;
        default: Serial.println(F(" checksum -> noise / long wire / weak power")); break;
      }
    }
  }

  delay(10);
}
