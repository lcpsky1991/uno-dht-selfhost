#include<DS18B20.h>
#include<SoftwareSerial.h>

SoftwareSerial mySerial(7, 6); // RX, TX
DS18B20 ds(2); 

  
void setup() {
   Serial.begin(9600); 
   mySerial.begin(57600);

  delay(1000);
   Serial.println("ESP8266 WIFI Test");
   mySerial.println("AT+GMR");
  
}

void loop() {
    Serial.println("Temp:"+String(ds.getTempC())+" C  ");
    delay(1000);
   while(mySerial.available()) {
   Serial.write(mySerial.read());
  }
}
