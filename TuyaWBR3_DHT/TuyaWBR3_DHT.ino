/*
 * ============================================================================
 *  Arduino UNO R3 + 涂鸦 WBR3 温湿度上报设备（最终版）
 * ----------------------------------------------------------------------------
 *  硬件（按实物照片确认）：
 *    - MCU 控制板   : Arduino UNO R3（ATmega328P，5V 逻辑，只有 1 个硬件串口）
 *    - Wi-Fi 通信板 : 涂鸦 TYDE5-WBR3-MCU-1 V1.0.0（三明治 Wi-Fi MCU 通信板）
 *                     板载 WBR3 模组（Realtek RTL8720CF，Wi-Fi+BLE，已烧通用固件）
 *    - 温湿度传感器 : 37 合一套件 KY-015 / DHT11 模块（蓝色塑料外壳，三针 S / + / -）
 *                     板载上拉电阻，无需外加；供电 3.3~5.5V
 *                     量程 0~50℃ / 20~90%RH，分辨率 1℃ / 1%RH，最快 1 秒出一次新值
 *
 *  ★★ 修改本文件后必须重新打开 Arduino IDE 标签页 ★★
 *    Arduino IDE 1.8.x 会把文件读进内存缓冲区。若标签页一直开着，你在 IDE 里
 *    编辑/保存（或直接点上传）时，IDE 会用【缓冲区里的旧内容】覆盖磁盘，
 *    导致外部改动「看起来没生效」，并重新冒出 DHT.h / SUCCESS 这类已修复的报错。
 *    每次拿到更新后：关闭该标签页（或完全退出 IDE）→ 重新打开本文件，
 *    确认已看不到 #include <DHT.h> 再编译。
 *
 *  接线（串口必须交叉，接反是最常见故障）：
 *    UNO D0 (RX)  <--->  WBR3 板 TXD
 *    UNO D1 (TX)  <--->  WBR3 板 RXD
 *    UNO 5V       <--->  WBR3 板 5V / VCC（通信板自带 LDO 降成 3.3V 给 WBR3）
 *    UNO GND      <--->  WBR3 板 GND              必须共地
 *
 *    DHT11 模块三针（面对丝印从左到右，切勿按位置猜）：
 *      左  S（DATA）<--->  UNO D2
 *      中  +（VCC） <--->  UNO 5V    ← 中间是电源，不是地！接反会烧传感器
 *      右  -（GND）<--->  UNO GND
 *    模块已板载上拉电阻（KY-015 约 1K）与滤波电容，不要再外接 10K。
 *
 *    UNO D7       <--->  轻触按键  --->  GND     配网键，低电平有效
 *    UNO D13 (L)  : 板载 LED，配网中闪烁，连云成功后熄灭
 *
 *  【三条铁律】
 *   1. 烧录前必须把 WBR3 通信板整块从 UNO 上拔下（或断开 D0/D1）。
 *      D0/D1 同时是 USB 下载口，被模组强驱会报 avrdude: stk500_getsync()
 *      ... not in sync: resp=0x00。
 *   2. Serial(9600) 已被 Tuya_WiFi_MCU_SDK 接管，禁止任何 Serial.print/println，
 *      否则打印内容会变成脏帧发给模组，导致心跳超时、设备反复离线。
 *      想看模组日志：USB-TTL 接板上 CN5 的 LOG + GND，115200 8N1。
 *   3. PID 必须是 16 位，且与平台 DP 定义一致（见下）。
 *
 *  PID 从哪来（iot.tuya.com）：
 *    产品 → 产品开发 → 创建产品 → 标准类目搜「温湿度传感器」
 *    → 智能化方式选「产品开发」（不是零代码 / SoC）
 *    → 产品方案选「自定义方案 / MCU SDK 开发」← 本工程走的就是 MCU 串口对接
 *    → 通讯协议选 Wi-Fi → 创建
 *    → 「01 功能定义」页面，产品名称下方即显示「产品 ID(PID)」
 *    已有产品：产品列表点开产品，功能定义页 / 产品详情「基本信息」处可看。
 *    PID 形如 6nwnhhsm5qiscvj6，16 位字母数字混合；纯数字 ID 不是 PID。
 *    MCU 通用串口对接只需 PID，不需要 AppKey/AppSecret、云应用、授权码、license。
 *
 *  平台功能点（涂鸦官方《开发温湿度传感器》标准定义，勿改）：
 *    DP 1  temp_current     当前温度  只上报 / 数值型  范围 -100~600  间距 1  倍数 1  ℃
 *    DP 2  humidity_value   当前湿度  只上报 / 数值型  范围 0~1000    间距 1  倍数 1  %
 *    DP 4  battery_percentage 不勾选（本工程未实现）
 *    「倍数 1」= 上报值放大 10 倍（25℃ → 250，App 显示 25.0℃）。
 *    涂鸦官方 SHT30 例程把平台倍数改成 2、代码 ×100，也能跑，但代码与平台必须一致。
 *    DHT11 只输出整数，×10 后末位恒为 0（25℃ → 250），属正常；
 *    想看 0.1℃ 跳变请换 DHT22 / SHT30，或把平台倍数设为 0 且 DP_SCALE 改 1。
 *
 *  依赖（Arduino IDE → 工具 → 管理库）：
 *    - 仅 Tuya_WiFi_MCU_SDK（涂鸦官方 MCU SDK Arduino 库 v0.0.3）
 *      已装到 C:\Users\Administrator\Documents\Arduino\libraries\Tuya_WiFi_MCU_SDK
 *      该库 config.h 在根目录、src/*.h 用 #include "../config.h"，必须整包安装。
 *      库内成功宏是 TY_SUCCESS=1（官方 README 示例写的 SUCCESS 并不存在）。
 *    - DHT11 驱动为本文件内置单总线实现，不需要 Adafruit DHT / Unified Sensor。
 *    - SHT30 分支只用内置 Wire.h。
 *
 *  上电前先跑两个零依赖自检（本目录下子工程，均不用装库）：
 *    HardwareCheck/HardwareCheck.ino   拔通信板，串口 9600 验证 DHT11 三针与 D7 按键
 *    Wbr3LinkCheck/Wbr3LinkCheck.ino  插通信板，用 D13 实测拨动开关档位、串口与波特率
 *
 *  ---------------------------------------------------------------------------
 *  【怎么联网 / 配网步骤】
 *
 *  A. 平台侧一次性准备（iot.tuya.com，缺一项 App 里就看不到设备）
 *     1) 产品已创建、PID 已填入代码、DP 1 / DP 2 已定义（见上表）。
 *     2)「02 设备面板」必须选一个面板：公版面板或调试用的「自由配置面板」。
 *        不选面板的话设备能上线，但 App 里没有界面可看数值。
 *     3)「03 硬件开发」确认通讯方案为 MCU SDK / 模组通用固件。
 *        开发调试阶段【不需要发布产品】，公版 App 可直接配网调试；
 *        「发布产品」是量产上线才做的最后一步。
 *     4) App 账号与 IoT 平台账号要在同一数据区域（国内用中国区 tuyacn）。
 *        需要看后台数据时：产品 →「设备调试」→ 新增真实设备调试 →
 *        按 App 账号或设备 ID 添加。
 *
 *  B. 网络条件（涂鸦官方明确要求）
 *     - WBR3 = RTL8720CF 单频模组，【只支持 2.4GHz】，不支持 5G；
 *       WBR3D（RTL8720DN）才是双频。手机也必须连在 2.4G 上。
 *     - Wi-Fi 密码正确、路由器开启 2.4G、三者尽量靠近。
 *
 *  C. 设备侧：按 D7 让模组进入配网态（两种模式官方都建议做）
 *     短按一下（>80ms）→ SMART_CONFIG / EZ 快连 → D13 250ms 快闪
 *     长按 ≥3 秒       → AP_CONFIG / 热点配网 → D13 1500ms 慢闪
 *     mcu_set_wifi_mode() 会清掉旧配网信息并进入指定模式。
 *     ⚠️ 模组已绑过别的账号时，先在 App 里「移除设备」再按键重配。
 *
 *  D. App 侧：涂鸦智能 / 智能生活 → 右上角「+」→ 添加设备
 *     EZ 模式：选「传感器 → 温湿度传感器」（或自动发现）
 *       → 确认「指示灯在快闪」→ 输入 2.4G Wi-Fi 密码 → 等待配网成功
 *     AP 模式：右上角「其他方式」→「热点配网 / 兼容模式」
 *       → 输密码 → 按提示把【手机 Wi-Fi】连到设备热点（SmartLife_XXXX）
 *       → 回到 App 等待成功
 *     ⚠️ 模组配网模式与 App 选的模式必须一致：快闪↔快连，慢闪↔热点配网。
 *        SmartConfig 是广播一对多，复杂网络易失败；AP 一对一更可靠，配不上就换它。
 *
 *  E. 成功判定
 *     D13 常亮（0x03 连上路由器）→ 熄灭（0x04 已连云）→ App 面板出现温湿度
 *     → 云端「设备调试」页看到 DP 1 / DP 2 的上报记录
 *
 *  D13 灯态对照（涂鸦官方 MCU SDK 规范）：
 *     250ms 快闪 = EZ 待配网     1500ms 慢闪 = AP 待配网
 *     常亮       = 已连路由器   熄灭       = 已连云 / 已配置未连上路由器 / 低功耗
 *     500ms 慢闪 = 状态未知 0xff：模组状态帧没到 MCU，查串口 / 拨动开关 / 波特率
 *  ---------------------------------------------------------------------------
 * ============================================================================
 */

#include <Arduino.h>
#include <TuyaWifi.h>

/* ==================== ① 传感器选型：只保留一个 ==================== */
#define SENSOR_DHT
// #define SENSOR_SHT30

/* ==================== ② 涂鸦产品凭证 ==================== */
#define TUYA_PID      "6nwnhhsm5qiscvj6"   /* iot.tuya.com 功能定义页的 16 位 PID */
#define TUYA_MCU_VER  "1.0.0"             /* MCU 软件版本，格式 x.x.x */

/* 编译期断言：库里 PID_LEN 硬编码 16，init() 固定按 16 字节 memcpy 产品 ID。
   短 PID 会在 JSON 里带 \0 导致模组拒绝、设备永远离线且毫无提示，故提前拦下。
   sizeof(字符串字面量) 含结尾 \0，16 字符应为 17。 */
typedef char tuya_pid_must_be_exactly_16_chars[(sizeof(TUYA_PID) == 17) ? 1 : -1];

/* ==================== ③ DP 定义与数值缩放 ==================== */
#define DPID_TEMP_CURRENT     1
#define DPID_HUMIDITY_CURRENT 2

/* 1   = 平台「倍数 0」，整数显示（25℃ 上报 25）
   10  = 平台「倍数 1」，标准 DP 默认（25℃ 上报 250 → App 显示 25.0℃）
   100 = 平台「倍数 2」，涂鸦官方 SHT30 例程（25.6℃ 上报 2560）
   必须与 iot.tuya.com 上该 DP 的「倍数 / 数值范围」配置一致 */
#define DP_SCALE  10

/* ==================== ④ 引脚与周期 ==================== */
#define WIFI_KEY_PIN         7     /* 配网按键，内部上拉，低有效 */
#define DHT_DATA_PIN         2     /* DHT 模块 S 脚 */
#define SAMPLE_INTERVAL_MS   60000UL /* 采集上报周期；调试可改 10000UL，量产建议 300000UL */

/* ==========================================================================
 *  传感器驱动
 * --------------------------------------------------------------------------
 *  DHT11 分支：内置单总线时序，零第三方库依赖。
 *  所有等待都带 micros() 超时，S 线没接 / 供电接反也不会死循环卡住。
 *  返回 0=成功；1=起始信号失败；2=响应超时；3=数据位超时；4=校验和错。
 * ========================================================================== */
#if defined(SENSOR_DHT)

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

  /* 主机起始信号：拉低 ≥18ms，再拉高 20~40us */
  pinMode(DHT_DATA_PIN, OUTPUT);
  digitalWrite(DHT_DATA_PIN, LOW);
  delay(20);
  digitalWrite(DHT_DATA_PIN, HIGH);
  delayMicroseconds(40);
  pinMode(DHT_DATA_PIN, INPUT_PULLUP);   /* 模块已板上拉，内部上拉再兜一层 */

  /* DHT 响应：约 80us 低 + 80us 高。切输入时可能已是低电平，两种时序都兼容 */
  if (!dht_wait_leave(HIGH, 200)) return 1;   /* 等总线被 DHT 拉低 */
  if (!dht_wait_leave(LOW,  200)) return 2;   /* 80us 响应低结束 */
  if (!dht_wait_leave(HIGH, 200)) return 2;   /* 80us 响应高结束 */

  /* 40 bit：50us 低电平 + (26~28us 高 = 0 / 70us 高 = 1) */
  for (uint8_t i = 0; i < 40; i++) {
    if (!dht_wait_leave(LOW, 100)) return 3;
    unsigned long t0 = micros();
    if (!dht_wait_leave(HIGH, 150)) return 3;
    unsigned long high_us = micros() - t0;
    dht_buf[i >> 3] <<= 1;
    if (high_us > 40) dht_buf[i >> 3] |= 1;
  }

  pinMode(DHT_DATA_PIN, OUTPUT);
  digitalWrite(DHT_DATA_PIN, HIGH);   /* 释放总线 */

  uint8_t sum = dht_buf[0] + dht_buf[1] + dht_buf[2] + dht_buf[3];
  if (sum != dht_buf[4]) return 4;

  /* DHT11 帧：湿度整数 / 湿度小数 / 温度整数 / 温度小数 / 校验和 */
  h = dht_buf[0];
  t = dht_buf[2];
  return 0;
}

#elif defined(SENSOR_SHT30)

  #include <Wire.h>
  #define SHT30_ADDR 0x44   /* ADDR 接高电平时改 0x45 */

#else
  #error "请在 SENSOR_DHT / SENSOR_SHT30 中定义一个传感器"
#endif

/* ==================== 全局对象与状态 ==================== */
TuyaWifi my_device;

/* [][0] = DP ID，[][1] = DP 类型；必须与平台功能点逐条对齐 */
unsigned char dp_array[][2] = {
  {DPID_TEMP_CURRENT,     DP_TYPE_VALUE},
  {DPID_HUMIDITY_CURRENT,  DP_TYPE_VALUE},
};

/* init() 的签名是 unsigned char*，用 char 数组 + 显式转换最稳妥 */
char pid[]     = TUYA_PID;
char mcu_ver[] = TUYA_MCU_VER;

long  g_temp = 0;            /* 已按 DP_SCALE 缩放后的整数值 */
long  g_humi = 0;
bool  g_has_sample = false;  /* 未成功采集前绝不向云端上报 */
bool  g_first_run  = true;   /* 上电立即采一次 */

unsigned long g_last_sample = 0;
unsigned long g_last_blink  = 0;
unsigned char g_led_state   = LOW;

/* ==================== 前置声明 ==================== */
unsigned char dp_process(unsigned char dpid, const unsigned char value[], unsigned short length);
void dp_update_all(void);
void handle_wifi_key(void);
void handle_led(void);
void report_if_online(void);
bool read_sensor(long &t, long &h);
void guard_pid(void);

#if defined(SENSOR_SHT30)
unsigned char sht30_crc(unsigned char *data, unsigned int count);
#endif

/* ==========================================================================
 *  占位 PID 保护：0x01 产品信息应答带错 PID 会让模组初始化失败，
 *  表现为「设备一直离线」且没有任何提示。用 D13 快闪给出硬提示。
 * ========================================================================== */
void guard_pid(void)
{
  if (pid[0] != 'x' || pid[1] != 'x') return;   /* 已替换，正常放行 */

  pinMode(LED_BUILTIN, OUTPUT);
  while (true) {
    digitalWrite(LED_BUILTIN, HIGH);
    delay(100);
    digitalWrite(LED_BUILTIN, LOW);
    delay(100);
  }
}

/* ==========================================================================
 *  setup：串口必须先起，SDK 再注册
 * ========================================================================== */
void setup()
{
  guard_pid();   /* 未换 PID 就直接快闪报警，不启动协议栈 */

  /* SDK 构造函数已接管默认 Serial(D0/D1)，这里只做波特率初始化。
     模组通用固件支持 9600 / 115200 自适应，官方例程固定 9600，保持一致最稳。 */
  Serial.begin(9600);

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  pinMode(WIFI_KEY_PIN, INPUT_PULLUP);

#if defined(SENSOR_DHT)
  pinMode(DHT_DATA_PIN, INPUT_PULLUP);   /* 空闲态；起始信号由 dht11_read 自己拉 */
#elif defined(SENSOR_SHT30)
  Wire.begin();                          /* UNO R3：SDA = A4，SCL = A5 */
#endif

  /* 涂鸦协议栈初始化，顺序不可颠倒 */
  my_device.init((unsigned char *)pid, (unsigned char *)mcu_ver);   /* 0x01 产品信息应答 */
  my_device.set_dp_cmd_total(dp_array, sizeof(dp_array) / sizeof(dp_array[0]));
  my_device.dp_process_func_register(dp_process);       /* DP 下发回调 */
  my_device.dp_update_all_func_register(dp_update_all);  /* 0x08 状态查询回调 */
}

/* ==========================================================================
 *  loop：uart_service() 必须高频调用，禁止长 delay 阻塞
 * ========================================================================== */
void loop()
{
  my_device.uart_service();   /* 心跳 0x00 / 产品信息 0x01 / 联网状态 0x03 / 状态查询 0x08 */

  handle_wifi_key();
  handle_led();

  if (g_first_run || (millis() - g_last_sample >= SAMPLE_INTERVAL_MS)) {
    g_first_run = false;
    g_last_sample = millis();

    if (read_sensor(g_temp, g_humi)) {
      g_has_sample = true;
      report_if_online();
    }
    /* 读取失败时保留上一次有效值，绝不上报 0 或 NaN 污染面板 */
  }
}

/* ==========================================================================
 *  配网触发（非阻塞状态机，绝不长时间卡住 loop）
 *    短按 D7（>80ms）        → SMART_CONFIG，EZ / Wi-Fi 快连，操作简便
 *    长按 D7 ≥3 秒           → AP_CONFIG，热点配网，一对一更可靠
 *  官方建议两种模式都实现：SmartConfig 是广播、一对多，网络环境复杂或路由器
 *  不支持时容易失败；AP 配网稍繁琐但稳定。mcu_set_wifi_mode() 会清除旧配网
 *  信息并明确进入指定模式；另有 mcu_reset_wifi() 每调用一次在 AP/Smart 间轮切。
 *  ⚠️ App 端选的配网方式必须与模组一致，否则一定配不上。
 * ========================================================================== */
#define KEY_LONG_MS  3000UL

void handle_wifi_key()
{
  static bool pressed = false;
  static bool long_fired = false;
  static unsigned long press_start = 0;

  bool down = (digitalRead(WIFI_KEY_PIN) == LOW);

  /* 按下沿：消抖后记录起点 */
  if (down && !pressed) {
    delay(80);                                  /* 消抖 */
    if (digitalRead(WIFI_KEY_PIN) == LOW) {
      pressed = true;
      long_fired = false;
      press_start = millis();
    }
    return;
  }

  /* 持续按住达到 3 秒：立刻切到 AP 配网 */
  if (pressed && down && !long_fired && (millis() - press_start >= KEY_LONG_MS)) {
    my_device.mcu_set_wifi_mode(AP_CONFIG);
    long_fired = true;
    return;
  }

  /* 松开沿：若没触发过长按，则按短按处理 */
  if (pressed && !down) {
    if (!long_fired) my_device.mcu_set_wifi_mode(SMART_CONFIG);
    pressed = false;
    long_fired = false;
  }
}

/* ==========================================================================
 *  状态灯：对齐涂鸦官方 MCU SDK 的配网指示规范（TuyaDefs.h 状态值）
 *    0x00 SMART_CONFIG_STATE   → 250ms 快闪   EZ 待配网（App 选「指示灯快闪」）
 *    0x01 AP_STATE             → 1500ms 慢闪  AP 待配网（App 选「热点配网/兼容模式」）
 *    0x02 WIFI_NOT_CONNECTED   → 熄灭        已配置但没连上路由器
 *    0x03 WIFI_CONNECTED       → 常亮        已连上路由器，正在连云
 *    0x04 WIFI_CONN_CLOUD      → 熄灭        连云成功（本工程的成功态）
 *    0x05 WIFI_LOW_POWER       → 熄灭        低功耗
 *    0xff WIFI_SATE_UNKNOW     → 500ms 慢闪  模组状态帧根本没到 MCU：
 *                                          串口不通 / 拨动开关档位错 / 波特率不对
 *  0xff 必须闪，否则「灯灭」既可能是已连云也可能是完全没通信，无法区分。
 * ========================================================================== */
void handle_led()
{
  unsigned char st = my_device.mcu_get_wifi_work_state();
  unsigned long period = 0;   /* 0 = 不闪 */
  bool steady_on = false;

  switch (st) {
    case SMART_CONFIG_STATE:  period = 250;  break;
    case AP_STATE:            period = 1500; break;
    case WIFI_CONNECTED:      steady_on = true; break;
    case WIFI_NOT_CONNECTED:                    /* 熄灭 */
    case WIFI_CONN_CLOUD:
    case WIFI_LOW_POWER:     break;
    default:                  period = 500;  break;   /* 含 WIFI_SATE_UNKNOW */
  }

  if (period == 0) {
    g_led_state = steady_on ? HIGH : LOW;
    digitalWrite(LED_BUILTIN, g_led_state);
    return;
  }

  if (millis() - g_last_blink >= period) {
    g_last_blink = millis();
    g_led_state = (g_led_state == LOW) ? HIGH : LOW;
    digitalWrite(LED_BUILTIN, g_led_state);
  }
}

/* ==========================================================================
 *  DP 上报：仅在已连上路由器 / 已连云时发送
 *  第三个参数按涂鸦官方 SHT30 例程固定传 1（库实现中该参数未被使用）
 * ========================================================================== */
void report_if_online()
{
  unsigned char st = my_device.mcu_get_wifi_work_state();
  if (st != WIFI_CONNECTED && st != WIFI_CONN_CLOUD) return;
  if (!g_has_sample) return;

  my_device.mcu_dp_update(DPID_TEMP_CURRENT,     g_temp, 1);
  my_device.mcu_dp_update(DPID_HUMIDITY_CURRENT, g_humi, 1);
}

/* 模组上电或检测到 MCU 重启会发 0x08 状态查询，此处必须补齐全部 DP */
void dp_update_all(void)
{
  if (!g_has_sample) return;
  my_device.mcu_dp_update(DPID_TEMP_CURRENT,     g_temp, 1);
  my_device.mcu_dp_update(DPID_HUMIDITY_CURRENT, g_humi, 1);
}

/* 本设备只有「只上报」DP，云端不会下发；若后续增加可写 DP 在此解析。
   必须返回 TY_SUCCESS(=1)：库内 data_handle() 用 TY_SUCCESS == ret 判定成功；
   官方 README 示例里的 SUCCESS 宏在 v0.0.3 中并不存在。 */
unsigned char dp_process(unsigned char dpid, const unsigned char value[], unsigned short length)
{
  /* 示例：unsigned long v = my_device.mcu_get_dp_download_data(dpid, value, length); */
  (void)dpid;
  (void)value;
  (void)length;
  return TY_SUCCESS;
}

/* ==========================================================================
 *  传感器读取：统一输出「已按 DP_SCALE 缩放的整数」
 *  返回 false 表示本次读取无效（超时 / 校验失败 / 越界）
 * ========================================================================== */
bool read_sensor(long &t, long &h)
{
#if defined(SENSOR_DHT)

  int ti = 0, hi = 0;
  if (dht11_read(ti, hi) != 0) return false;
  /* 合理性过滤，兼容后续换成 DHT22（按 DHT11 帧解析时数值会明显异常） */
  if (ti < -40 || ti > 80) return false;
  if (hi < 0   || hi > 100) return false;
  t = (long)ti * DP_SCALE;   /* DHT11 只输出整数，末位恒 0 */
  h = (long)hi * DP_SCALE;
  return true;

#elif defined(SENSOR_SHT30)

  float tf = 0.0f, hf = 0.0f;
  unsigned char d[6];
  Wire.beginTransmission(SHT30_ADDR);
  Wire.write(0x2C);                     /* 单次测量，clock stretching 使能 */
  Wire.write(0x06);
  if (Wire.endTransmission() != 0) return false;

  delay(500);                          /* 沿用涂鸦官方例程；模组心跳超时 3s，此阻塞可接受 */

  Wire.requestFrom(SHT30_ADDR, 6);
  if (Wire.available() != 6) return false;
  for (int i = 0; i < 6; i++) d[i] = Wire.read();

  /* 6 字节：T_MSB T_LSB T_CRC H_MSB H_LSB H_CRC */
  if (sht30_crc(d, 2) != d[2] || sht30_crc(d + 3, 2) != d[5]) return false;

  tf = ((((d[0] * 256.0f) + d[1]) * 175.0f) / 65535.0f) - 45.0f;
  hf = (((d[3] * 256.0f) + d[4]) * 100.0f) / 65535.0f;

  if (tf < -40.0f || tf > 80.0f) return false;
  if (hf < 0.0f   || hf > 100.0f) return false;

  /* 四舍五入后按平台倍数放大；负值单独处理，避免 AVR 上 roundf 依赖 */
  t = (long)(tf * DP_SCALE + (tf >= 0 ? 0.5f : -0.5f));
  h = (long)(hf * DP_SCALE + 0.5f);
  return true;

#endif
}

#if defined(SENSOR_SHT30)
/* SHT3x CRC-8：多项式 0x31，初值 0xFF */
unsigned char sht30_crc(unsigned char *data, unsigned int count)
{
  unsigned char crc = 0xFF;
  for (unsigned int i = 0; i < count; ++i) {
    crc ^= data[i];
    for (unsigned char bit = 8; bit > 0; --bit) {
      crc = (crc & 0x80) ? (unsigned char)((crc << 1) ^ 0x31)
                         : (unsigned char)(crc << 1);
    }
  }
  return crc;
}
#endif

/* ==========================================================================
 *  排错速查（现象 → 首查项）
 *   · 编译报 DHT.h: No such file / 'SUCCESS' was not declared
 *       → 你在编译 Arduino IDE 里的旧缓冲区，磁盘文件已更新但 IDE 没重读。
 *         关闭该标签页（或完全退出 IDE）→ 重新打开本文件 → 确认无 #include <DHT.h>。
 *   · 编译报 tuya_pid_must_be_exactly_16_chars 相关错误
 *       → TUYA_PID 不是 16 位；库按固定 16 字节发产品信息，短 PID 会让设备永远离线。
 *   · D13 上电就 100ms 快闪       → TUYA_PID 还是占位符，guard_pid 在报警
 *   · avrdude: stk500_getsync() ... not in sync: resp=0x00
 *       → 328P 完全没回应下载同步，九成是 WBR3 通信板还插着：D0(RX) 被模组 TXD
 *         强驱，USB→16U2→328P 的下载数据被淹没。整块拔下通信板再上传，不是代码问题。
 *         依次再查：端口选错 / 串口监视器或串口助手占着 COM / 用了只供电的 USB 线 /
 *         板卡不是 Arduino Uno(ATmega328P) / 自动复位失败（点上传瞬间按一下 RESET）。
 *         若通信板拨动开关是串口切换档，拨到另一侧也能腾出 D0/D1（需实测确认）。
 *   · 上电 30s 后 D13 一直慢闪、App 无设备
 *       → 模组状态帧根本没到 MCU：烧 Wbr3LinkCheck.ino，用 D13 实测拨动开关档位 /
 *         波特率 / TXD-RXD 接法
 *   · 设备反复离线 / 心跳超时      → 代码里混入了 Serial.print；或 TXD/RXD 接反
 *   · App 搜不到设备 / 配网超时    → 依次查：
 *       1) 模组配网模式与 App 选的不一致（快闪↔快连 EZ、慢闪↔热点/兼容模式）；
 *       2) 手机或路由器用了 5G（WBR3 只支持 2.4GHz）、Wi-Fi 密码错、距离太远；
 *       3) D13 是 500ms 慢闪 → 根本没进配网态，先查串口链路与拨动开关；
 *       4) 模组已被别的账号绑定 → App 里先移除设备再重配；
 *       5) 平台「02 设备面板」没选面板 → 设备能上线但 App 里看不到；
 *       6) 涂鸦官方明确：配网失败要核对 0x01 命令 MCU 上报的 PID 是否正确；
 *       7) SmartConfig 广播在复杂网络下易失败，长按 D7 切 AP 热点配网重试。
 *   · 配上了但连不上服务器        → 2.4G / 密码 / 路由器 DHCP / 模组天线离金属 ≥15mm
 *   · 面板有设备但数值是 0        → PID / DP ID 不对，或 g_has_sample 一直为 false
 *                                  重点查 DHT 三针：中间那根是 VCC，不是 GND
 *   · 温湿度恒定不变 / 一直无效   → S 线接错脚、接触不良，或读得太快（< 1s）
 *   · 温度显示差 10 倍            → DP_SCALE 与平台「倍数」不一致
 *   · App 温度末位永远是 .0      → DHT11 分辨率只有 1℃，正常；要小数请换 DHT22 / SHT30
 *   · WBR3 频繁重启                → 3.3V 供电不足（TX 峰值约 280mA），勿用 UNO 板载 3V3 直供裸模组
 * ========================================================================== */
