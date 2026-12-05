/*
 * ============================================================================
 *  硬件自检 ②：WBR3 通信板串口链路 / 拨动开关档位（零依赖）
 * ----------------------------------------------------------------------------
 *  解决什么问题：
 *    之前没能从照片确认通信板右侧黑色拨动开关的档位含义。不用查原理图了，
 *    直接实测：WBR3 通用固件上电后即使收不到 MCU 应答，也会周期性发
 *    0x55 0xAA 开头的帧（心跳 0x00 等）。只要 UNO 的 D0(RX) 上能看到帧头，
 *    就同时证明了：模组在跑、供电正常、拨动开关把串口切到了 UNO D0/D1、
 *    TXD/RXD 中「模组发 → UNO 收」这一根是对的。
 *
 *  【烧录时拔板，运行时插板】
 *    忘了拔的典型报错：avrdude: stk500_getsync() attempt X of 10: not in sync: resp=0x00
 *    D0(RX) 被模组 TXD 强驱，bootloader 收不到同步字。整块拔板重传即可，不是代码问题。
 *    不想反复插拔的话，可试把通信板上的拨动开关拨到另一侧（若它是串口切换档）。
 *    1. 拔下 WBR3 通信板 → 上传本程序
 *    2. 插回通信板 → 上电（USB 或 DC 都行）
 *    3. 只看板载 D13(L) 灯，**不要**打开串口监视器
 *       （硬件 Serial 已被本程序用来收模组数据，往 USB 打印会互相干扰）
 *
 *  D13 判读：
 *    ● 常亮                → 9600 收到 ≥2 个 55AA 帧：链路 OK，
 *                            主工程保持 Serial.begin(9600)，可以直接烧
 *    ● 200ms 快闪           → 只有 115200 才收到帧：固件/档位是 115200，
 *                            需把主工程 Serial.begin 改成 115200
 *    ● 500ms 慢闪           → 正在自动扫描波特率（前 16 秒内属正常）
 *    ● 1s 一次慢闪（最终）  → 两种波特率都没收到帧，依次检查：
 *                              a) 拨动开关拨到另一侧，重新上电再试 ← 最常见
 *                              b) TXD/RXD 是否接反（D0←TXD，D1→RXD）
 *                              c) 5V / GND 是否接通，CN5 供电跳线
 *                              d) 换 DC 7~12V 外部供电（WBR3 TX 峰值约 280mA）
 *
 *  选配日志：把 ENABLE_LOG_TX 改成 1，USB-TTL 的 RX 接 UNO D3、共地，
 *            串口助手开 9600 可看到帧头计数。默认关闭，避免软串口关中断
 *            影响 115200 高速接收（不接 USB-TTL 也完全不影响自检功能）。
 *
 *  说明：本程序只「听」不应答，模组会因为收不到心跳应答而认为 MCU 离线，
 *        这是预期现象，不影响帧头检测。自检完记得烧回主工程。
 * ============================================================================
 */

#define ENABLE_LOG_TX 0

#define LED_PIN  13
#define SCAN_WINDOW_MS  8000UL   /* 每档波特率的监听窗口 */

#if ENABLE_LOG_TX
  #include <SoftwareSerial.h>
  SoftwareSerial logTX(4, 3);    /* RX=D4(不用)，TX=D3 → USB-TTL 的 RX */
  #define LOG(s)  do { logTX.println(F(s)); } while (0)
#else
  /* 关闭日志时宏体必须整体为空。
     不能写 if (ENABLE_LOG_TX) logTX.println(...)：那只挡运行时分支，
     编译器照样会对 logTX 做名称查找，而此时声明已被剔除 → not declared。 */
  #define LOG(s)  do { } while (0)
#endif

static uint8_t  g_stage  = 0;    /* 0=9600 扫描中, 1=115200 扫描中, 2=已出结论 */
static uint8_t  g_result = 0;   /* 0=无帧, 1=9600 收到, 2=115200 收到 */
static uint16_t g_frames = 0;
static uint8_t  g_prev   = 0;
static unsigned long g_stage_start = 0;

void setup()
{
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

#if ENABLE_LOG_TX
  logTX.begin(9600);
#endif

  Serial.begin(9600);
  g_stage_start = millis();
  LOG("stage 0: listening @9600");
}

static void switch_to_115200()
{
  Serial.end();
  Serial.begin(115200);
  g_prev   = 0;
  g_frames = 0;
  g_stage  = 1;
  g_stage_start = millis();
  LOG("stage 1: listening @115200");
}

void loop()
{
  /* 只在「出现 55 AA 这个连续两字节组合」时计数，抗乱码误判 */
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    if (g_prev == 0x55 && b == 0xAA) {
      g_frames++;
#if ENABLE_LOG_TX
      logTX.print(F("frame #"));
      logTX.println(g_frames);
#endif
    }
    g_prev = b;
  }

  if (g_stage < 2) {
    if (g_frames >= 2) {
      g_result = g_stage + 1;
      g_stage  = 2;
      LOG("LINK OK");
    } else if (millis() - g_stage_start >= SCAN_WINDOW_MS) {
      if (g_stage == 0) {
        switch_to_115200();
      } else {
        g_stage  = 2;
        g_result = 0;
        LOG("NO FRAME at both baud rates");
      }
    }
  }

  /* LED 状态机：扫描中 500ms 翻转 / 9600 成功常亮 / 115200 成功 200ms 翻转
     / 无帧 1000ms 翻转，四种节奏互不混淆 */
  static unsigned long t_blink = 0;
  static bool on = false;
  unsigned long period;

  if (g_stage < 2) {
    period = 500;
  } else if (g_result == 1) {
    digitalWrite(LED_PIN, HIGH);
    return;
  } else if (g_result == 2) {
    period = 200;
  } else {
    period = 1000;
  }

  if (millis() - t_blink >= period) {
    t_blink = millis();
    on = !on;
    digitalWrite(LED_PIN, on ? HIGH : LOW);
  }
}
