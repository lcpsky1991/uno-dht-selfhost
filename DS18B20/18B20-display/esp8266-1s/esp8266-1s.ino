#include <ESP8266WiFi.h>
int ledPin = 2; // GPIO2 of ESP8266-01S
void setup() {
  
  pinMode(ledPin, OUTPUT);
  digitalWrite(ledPin, LOW);
}

void loop() {
  digitalWrite(ledPin, HIGH);
  delay(1000);           
  digitalWrite(ledPin, LOW);
  delay(1000);  
}
