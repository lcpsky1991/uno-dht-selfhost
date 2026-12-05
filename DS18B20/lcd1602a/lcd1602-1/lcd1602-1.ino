#include <LiquidCrystal.h>


const int rs = 7, en = 8, d4 = 9, d5 = 10, d6 = 11, d7 = 12;
LiquidCrystal lcd(rs, en, d4, d5, d6, d7);

void setup() {

  lcd.begin(16, 0);
  lcd.print("hello, world!");

}

void loop() {
  // 设置光标位置在第0列,第1行
  // 注意,行和列都是从0开始的
  lcd.setCursor(0, 1);
  //打印自开发板重置以来的秒数：
  lcd.print(millis()/1000);
}
