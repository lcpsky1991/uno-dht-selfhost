#include <LiquidCrystal.h> //引入依赖
#include<DS18B20.h>

DS18B20 ds(2); 
/* 初始化针脚 */
const int rs = 3;
const int en = 5;
const int d4 = 10;
const int d5 = 11; 
const int d6 = 12;
const int d7 = 13;
const int lcdlight = 9; //调节对比度
  
LiquidCrystal lcd(rs, en, d4, d5, d6, d7);


  
void setup() {
  
   pinMode(lcdlight,OUTPUT);
   analogWrite(lcdlight, 135);//用于调节对比度(0-255)
     
   lcd.begin(16, 2);//设置LCD要显示的列数、行数，即2行16列
   Serial.begin(9600); 

}

void loop() {
   lcd.setCursor(0, 0); //设置光标定位到第0列，第1行（从0开始）
   lcd.print("Temp:"+String(ds.getTempC())+" C  ");//打印从重置后的秒数
   lcd.setCursor(0, 1); //设置光标定位到第0列，第2行（从0开始）
   lcd.print(millis() / 1000);
}
