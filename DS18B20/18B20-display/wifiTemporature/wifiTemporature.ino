#include <WiFiEsp.h>
#include <SoftwareSerial.h>
#include<DS18B20.h>
#define ssid "Tenda_18B210"
#define pass "lvfang@0506"
#define OK "OK"
#define SENDOK "SEND OK"

DS18B20 ds(2);                                             
SoftwareSerial soft(7, 6); // RX, TX
bool serverLinked = false;
int status = WL_IDLE_STATUS;

unsigned long lastSend;
// Initialize the client library
void setup() {
  Serial.begin(9600);  
  InitWiFi();                                // 连接WiFi
  lastSend = 0;
}

void loop() {
 
  //连接TCP服务器
  if (!serverLinked) {
     connectTcp();//连接TCP服务器
  }else{
     if ( status == WL_CONNECTED &&  millis() - lastSend > 5000 ) { // 用于定时1秒钟发送一次数据
   
    String temp = getAndSendTemperatureAndHumidityData(); // 获取温湿度数据发送到MQTT服务器上去
      // Make a HTTP request:
    soft.print("AT+CIPSEND=");
    soft.print(temp.length());
     if(soft.find( ">" ) )
   {
      Serial.println("start to send data.....");
      soft.print(temp);
        
      soft.listen();
      soft.println();
      delay(500);
    }else{
      Serial.println("send  AT+CIPSEND failed");
    }
    
    Serial.println(temp);
    lastSend = millis();
  }
    } 
 

}

/*
 * 
 * 读取温湿度数据，然后发送到MQTT服务器上去
 * 
 */
String getAndSendTemperatureAndHumidityData()
{  
  return String(ds.getTempC());
}

void InitWiFi()
{
 soft.begin(9600);
  // initialize ESP module
  WiFi.init(&soft);

  // check for the presence of the shield
  if (WiFi.status() == WL_NO_SHIELD) {
    Serial.println("WiFi shield not present");
    // don't continue
    while (true);
  }

  // attempt to connect to WiFi network
  while ( status != WL_CONNECTED) {
    Serial.print("Attempting to connect to WPA SSID: ");
    Serial.println(ssid);
    // Connect to WPA/WPA2 network
    status = WiFi.begin(ssid, pass);
  }

  Serial.println("You're connected to the network");
  clear_buffer();
}

void clear_buffer(){
  while(soft.read()>= 0){}
  while(Serial.read()>= 0){}
}

// 连接TCP服务器
bool connectTcp() {
  bool linkOk = true;
  //连接服务器
  String s(F("AT+CIPSTART=\"TCP\",\"192.168.0.197\",8080"));// 字符串存入FLASH
  if (!doCMD(s, F("OK|CONNECTED"), 3000)) {
    linkOk = false;
  }
  if (linkOk) {
    // 登录，也是心跳包，1分钟内必须上报一次，如有其他定时上报，则可不使用本心跳包
    s = F("{\"method\": \"update\",\"gatewayNo\": \"01\",\"userkey\": \"123\"}");// 字符串存入FLASH
    doCMD("AT+CIPSEND=" + String(s.length()), ">", 3000);
    if (!doCMD(s, SENDOK, 3000)) {
      linkOk = false;
    }
  }
  if (!linkOk) {
    Serial.println(F("!!SERVER NOT CONNECTED!!"));
  } else {
  }
  serverLinked = linkOk;
  return linkOk;
}

// 执行AT指令
// cmd AT指令，返回值包含flag则true（2个以|分割），timeout超时时间ms（200的整数倍）
bool doCMD(String cmd, String flag, long timeout) {
  String str = "";
  soft.println(cmd);    //发送AT指令
  delay(300);
  flag.toLowerCase();// 小写
  // 限期时间
  long deadline = millis() + timeout;
  while (millis() < deadline)
  {
    str = "";
    while (soft.available()) {
      str += (char)soft.read();
      delay(2);
    }
    if (str != "") {
      Serial.println(str);// 打印输出
      str.toLowerCase();// 小写
      // 判断 flag 是否需要切割，以 | 切割，逻辑或关系
      String flag1 = "", flag2 = "";
      int commaPosition = flag.indexOf('|');
      if (commaPosition > -1)
      {
        flag1 = flag.substring(0, commaPosition);
        flag2 = flag.substring(commaPosition + 1, flag.length());
      }
      if (flag1 != "" && flag2 != "") {
        if (str.indexOf(flag1) > -1 || str.indexOf(flag2) > -1 ) {
          return true;
        }
      }
      if (str.indexOf(flag) > -1) {
        return true;
      }
    }
    delay(100);
  }
  return false;
}
