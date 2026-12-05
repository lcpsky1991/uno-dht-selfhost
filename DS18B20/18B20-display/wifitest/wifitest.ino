#include<SoftwareSerial.h>
SoftwareSerial mySerial(7, 6);  // RX, TX

void setup() {
  Serial.begin(9600);
  Serial.println("ESP8266 WIFI Test");
 
  Serial.println("hardware serial!");
  mySerial.begin(9600);//AT+UART=115200,8,1,0,0
  mySerial.println("software serial");
}

void loop() {
while(mySerial.available()) {
   Serial.write(mySerial.read());
  }
  
  while(Serial.available()){
        mySerial.write(Serial.read());
    }
}
