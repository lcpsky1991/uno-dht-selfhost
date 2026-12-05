#include<OneWire.h>
#include<DallasTemperature.h>
#define BUS 2
OneWire onewire(BUS);
DallasTemperature sensors(&onewire);
void setup() {
  //6.8k (DS18b20数字输出引脚需要接4.7k-10k上拉电阻)
  //针脚定义 面朝印字面，左为GND,右为VCC,中间为数字输出引脚（接4.7-10k上拉电阻）
  Serial.begin(9600);
  sensors.begin();
}
 
void loop() {
  // put your main code here, to run repeatedly:
   sensors.requestTemperatures();
   Serial.write("温度：");
   Serial.print(sensors.getTempCByIndex(0));
   Serial.println("摄氏度");
   delay(1000);
}
