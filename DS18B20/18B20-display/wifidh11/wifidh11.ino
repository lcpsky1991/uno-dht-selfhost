  
/*
 WiFiEsp example: WebClient
 This sketch connects to google website using an ESP8266 module to
 perform a simple web search.
 For more details see: http://yaab-arduino.blogspot.com/p/wifiesp-example-client.html
*/

#include "WiFiEsp.h"

#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <DHT_U.h>
#include "SoftwareSerial.h"

#define DHTPIN 2     // Digital pin connected to the DHT sensor 
// Emulate Serial1 on pins 6/7 if not present
#define DHTTYPE    DHT11     // DHT 11
SoftwareSerial Serial1(7, 6); // RX, TX

DHT_Unified dht(DHTPIN, DHTTYPE);

uint32_t delayMS;


char ssid[] = "Tenda_18B210";            // your network SSID (name)
char pass[] = "lvfang@0506";        // your network password
int status = WL_IDLE_STATUS;     // the Wifi radio's status

char server[] = "192.168.0.197";

// Initialize the Ethernet client object
WiFiEspClient client;

void setup()
{
  dht.begin();
  // Print temperature sensor details.
  sensor_t sensor;
  dht.temperature().getSensor(&sensor);
  // initialize serial for debugging
  Serial.begin(9600);
  // initialize serial for ESP module
  Serial1.begin(9600);
  // initialize ESP module
  WiFi.init(&Serial1);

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

  // you're connected now, so print out the data
  Serial.println("You're connected to the network");
  
  printWifiStatus();

  Serial.println();
  Serial.println("Starting connection to server...");
  // if you get a connection, report back via serial
  if (client.connect(server, 8080)) {
    Serial.println("Connected to server");
    // Make a HTTP request
//    client.println("GET /asciilogo.txt HTTP/1.1");
//    client.println("Host: arduino.cc");
//    client.println("Connection: close");
//    client.println();
  }
}

void loop()
{
  // if there are incoming bytes available
  // from the server, read them and print them
  while (client.available()) {
    char c = client.read();
    Serial.write(c);
  }

  // if the server's disconnected, stop the client
  if (!client.connected()) {
     client.stop();
     reconnect();
     IPAddress ip = WiFi.localIP();
     Serial.print("IP Address: ");
     Serial.println(ip);
  }
  if(client.connected()){
     // Get temperature event and print its value.
     sensors_event_t event;
     dht.temperature().getEvent(&event);
     String temp = String(event.temperature); // 获取温湿度数据发送到Http服务器上去
     dht.humidity().getEvent(&event);
     String h = String(event.relative_humidity); 
     Serial.println("temp:"+temp);
     Serial.println("humidity:"+h);
     String content = "{\"temperature\":\""+temp+"\",\"humidity\":\""+h+"\"}";
     client.println("POST /env/params HTTP/1.1");
     client.println("Host: 192.168.0.197:8080");
     client.println("Accept: */*");
     client.println("Content-Length: " + content.length());
     client.println("Content-Type: application/x-www-form-urlencoded");
     client.println();
     client.println(content);
     delay(2000);
  }
   if ( !client.connected() ) {
     reconnect();
     IPAddress ip = WiFi.localIP();
     Serial.print("IP Address: ");
     Serial.println(ip);
  }
}


void printWifiStatus()
{
  // print the SSID of the network you're attached to
  Serial.print("SSID: ");
  Serial.println(WiFi.SSID());

  // print your WiFi shield's IP address
  IPAddress ip = WiFi.localIP();
  Serial.print("IP Address: ");
  Serial.println(ip);

  // print the received signal strength
  long rssi = WiFi.RSSI();
  Serial.print("Signal strength (RSSI):");
  Serial.print(rssi);
  Serial.println(" dBm");
}
void reconnect() {
  // Loop until we're reconnected
  while (!client.connected()) {
    // Attempt to connect (clientId, username, password)
    if (client.connect(server, 8080)) {
      Serial.println( "[DONE]" );
    } else {
      delay( 5000 );
    }
  }
}
