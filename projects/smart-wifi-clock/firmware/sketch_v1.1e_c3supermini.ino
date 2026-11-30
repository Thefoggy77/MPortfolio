/*
 * Smart Clock + Weather — ESP32-C3 Super Mini
 * LED matrix : MAX7219 8x32  CLK=GPIO7 CS=GPIO20 DIN=GPIO8
 * OLED       : SSD1306 128x64 I2C  SDA=GPIO6 SCL=GPIO5
 * Battery sim: Pot SIG=GPIO2
 * Version    : v1.1e
 *
 * OLED screens (cycle 5s each):
 *   0 — Battery gauge
 *   1 — Alarm clock
 *   2 — Prayer times
 *   3 — Phone presence (HOME/AWAY)
 *   4 — Phone notification (holds until timeout)
 *
 * Phone notifications:
 *   Real device : open http://<ESP-IP> in phone browser (same WiFi)
 *                 type message → appears on OLED for 15s
 *   Wokwi sim   : type message in Serial Monitor → same result
 *
 * Libraries (Library Manager):
 *   ArduinoJson v6 | Adafruit SSD1306 | Adafruit GFX Library
 */

#include <SPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <time.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <esp_wifi.h>
#include "lwip/etharp.h"
#include "lwip/netif.h"

// ---- User config --------------------------------------------
#define WIFI_SSID   "Wokwi-GUEST"
#define WIFI_PASS   ""
#define OWM_KEY     "864e677661e7fbd19b428212b9762b48"
#define OWM_CITY    "Algiers"
#define OWM_CTRY    "DZ"
#define NTP_SRV     "pool.ntp.org"
#define GMT_OFF     3600
#define DST_OFF     0
#define BRIGHTNESS  8
#define SCROLL_MS   60
#define REFRESH_MS  600000UL
#define BATT_LOW    20

// Prayer location (Algiers)
#define PRAY_LAT    "36.7372"
#define PRAY_LON    "3.0865"
#define PRAY_METHOD 2         // ISNA=2, MWL=3, Egyptian=5

// Alarm
#define ALARM_H      7
#define ALARM_M      30
#define ALARM_DUR_S  30

// Notification timeout
#define NOTIF_DUR_MS 15000UL

// Phone presence detection
#define PHONE_MAC     "94:17:00:D3:A9:6A"  // your phone MAC
#define PHONE_CHECK_MS 30000UL              // ping every 30s

// ---- Pins ---------------------------------------------------
#define PIN_CLK  7
#define PIN_CS  20
#define PIN_DIN  8
#define PIN_SDA  6
#define PIN_SCL  5
#define PIN_BAT  2

// ---- Constants ----------------------------------------------
#define NCOLS      32
#define CBUF      320
#define OLED_W    128
#define OLED_H     64
#define OLED_ADDR  0x3C
#define OLED_SW_MS 5000UL
#define NOTIF_SCREEN 4

// ---- MAX7219 regs -------------------------------------------
#define R_D0 0x01
#define R_DC 0x09
#define R_IN 0x0A
#define R_SC 0x0B
#define R_SD 0x0C
#define R_DT 0x0F

// ---- Font 5x7 -----------------------------------------------
static const uint8_t F[][5] PROGMEM = {
  {0x00,0x00,0x00,0x00,0x00},{0x7C,0x12,0x12,0x12,0x7E},
  {0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},
  {0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
  {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},
  {0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
  {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},
  {0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},
  {0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
  {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},
  {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
  {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},
  {0x61,0x51,0x49,0x45,0x43},{0x3E,0x51,0x49,0x45,0x3E},
  {0x00,0x42,0x7F,0x40,0x00},{0x72,0x49,0x49,0x49,0x46},
  {0x21,0x41,0x49,0x4D,0x33},{0x18,0x14,0x12,0x7F,0x10},
  {0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x31},
  {0x41,0x21,0x11,0x09,0x07},{0x36,0x49,0x49,0x49,0x36},
  {0x46,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},
  {0x06,0x09,0x09,0x06,0x00},{0x26,0x29,0x3E,0x29,0x26},
  {0x08,0x08,0x3E,0x08,0x08},{0x08,0x08,0x08,0x08,0x08},
};

// ---- Globals ------------------------------------------------
Adafruit_SSD1306 oled(OLED_W, OLED_H, &Wire, -1);
WebServer        server(80);

uint8_t cbuf[CBUF]; int clen=0;

float wxTemp=0,wxFeels=0; int wxHum=0;
char  wxDesc[24]="loading"; char wxCity[20]="---"; bool wxOk=false;
unsigned long lastFetch=0;

// Prayer times (HH:MM strings)
char pFajr[6]="--:--", pSunrise[6]="--:--", pDhuhr[6]="--:--";
char pAsr[6]="--:--",  pMaghrib[6]="--:--", pIsha[6]="--:--";
unsigned long lastPrayFetch=0;
#define PRAY_REFRESH_MS 43200000UL   // 12h

// Notification
char  notifMsg[64]="";
bool  notifActive=false;
unsigned long notifStartMs=0;

// Alarm
bool  almTriggered=false;
unsigned long almStartMs=0;

// Phone presence
bool  phoneHome=false;
unsigned long lastPhoneCheck=0;
char  phoneIP[16]="";

// OLED cycling
int  oledScreen=0;
unsigned long lastOledSw=0;

// ---- MAX7219 ------------------------------------------------
void mxAll(uint8_t r,uint8_t d){
  digitalWrite(PIN_CS,LOW);
  for(int i=0;i<4;i++){SPI.transfer(r);SPI.transfer(d);}
  digitalWrite(PIN_CS,HIGH);
}
void mxRow(uint8_t row,uint8_t* rd){
  digitalWrite(PIN_CS,LOW);
  for(int c=3;c>=0;c--){SPI.transfer(R_D0+row);SPI.transfer(rd[c]);}
  digitalWrite(PIN_CS,HIGH);
}
void mxInit(){
  mxAll(R_DT,0);mxAll(R_SC,7);mxAll(R_DC,0);
  mxAll(R_IN,BRIGHTNESS);mxAll(R_SD,1);
}
void mxClear(){uint8_t z[4]={};for(int r=0;r<8;r++)mxRow(r,z);}
void showCols(uint8_t* c){
  for(int row=0;row<8;row++){
    uint8_t rd[4]={};
    for(int ch=0;ch<4;ch++)
      for(int b=0;b<8;b++)
        if(c[ch*8+b]&(1<<(7-row))) rd[ch]|=(0x80>>b);
    mxRow(row,rd);
  }
}

// ---- Font helpers -------------------------------------------
int ci(char c){
  if(c==' ')return 0; if(c>='a'&&c<='z')return c-'a'+1;
  if(c>='A'&&c<='Z')return c-'A'+1; if(c>='0'&&c<='9')return c-'0'+27;
  if(c==':')return 37; if(c=='~')return 38; if(c=='%')return 39;
  if(c=='+')return 40; if(c=='-')return 41; return 0;
}
void addTxt(const char* s){
  for(int i=0;s[i]&&clen<CBUF-7;i++){
    int x=ci(s[i]);
    for(int k=0;k<5;k++) cbuf[clen++]=pgm_read_byte(&F[x][k]);
    cbuf[clen++]=0;
  }
}
void addPad(int n){for(int i=0;i<n&&clen<CBUF-1;i++) cbuf[clen++]=0;}
void showSt(const char* msg){
  uint8_t t[64];int n=0;
  for(int i=0;msg[i]&&n<58;i++){
    int x=ci(msg[i]);
    for(int k=0;k<5;k++) t[n++]=pgm_read_byte(&F[x][k]);
    t[n++]=0;
  }
  uint8_t w[NCOLS]={};
  int off=(NCOLS-n)/2;if(off<0)off=0;
  for(int i=0;i<n&&off+i<NCOLS;i++) w[off+i]=t[i];
  showCols(w);
}

// ---- Battery ------------------------------------------------
int readBat(){
  long s=0;
  for(int i=0;i<4;i++){s+=analogRead(PIN_BAT);delay(2);}
  return constrain((int)(s/4*100/4095),0,100);
}

// ---- Time ---------------------------------------------------
void getTime(char* buf){
  struct tm t;
  if(!getLocalTime(&t)){strcpy(buf,"00:00");return;}
  snprintf(buf,8,"%02d:%02d",t.tm_hour,t.tm_min);
}
void getDate(char* buf){
  struct tm t;
  if(!getLocalTime(&t)){strcpy(buf,"no date");return;}
  const char* D[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
  const char* M[]={"Jan","Feb","Mar","Apr","May","Jun",
                   "Jul","Aug","Sep","Oct","Nov","Dec"};
  snprintf(buf,24,"%s %02d %s %04d",
    D[t.tm_wday],t.tm_mday,M[t.tm_mon],t.tm_year+1900);
}

// ---- Weather ------------------------------------------------
void fetchWx(){
  if(WiFi.status()!=WL_CONNECTED)return;
  char url[128];
  snprintf(url,sizeof(url),
    "http://api.openweathermap.org/data/2.5/weather"
    "?q=%s,%s&units=metric&appid=%s",OWM_CITY,OWM_CTRY,OWM_KEY);
  HTTPClient http; http.begin(url);
  if(http.GET()==200){
    StaticJsonDocument<512> doc;
    if(!deserializeJson(doc,http.getStream())){
      wxTemp  = doc["main"]["temp"]       |0.0f;
      wxFeels = doc["main"]["feels_like"] |0.0f;
      wxHum   = doc["main"]["humidity"]   |0;
      strlcpy(wxDesc,doc["weather"][0]["description"]|"---",sizeof(wxDesc));
      strlcpy(wxCity,doc["name"]|OWM_CITY,sizeof(wxCity));
      wxOk=true;
    }
  }
  http.end(); lastFetch=millis();
}

// ---- Prayer times fetch (Aladhan API, free, no key) ---------
// Parses HH:MM from full time string e.g. "05:23 (CET)"
void parsePrayTime(const char* src, char* dst){
  if(!src||strlen(src)<5){strcpy(dst,"--:--");return;}
  // copy only first 5 chars HH:MM
  strncpy(dst,src,5); dst[5]='\0';
}

void fetchPrayer(){
  if(WiFi.status()!=WL_CONNECTED)return;
  struct tm t; if(!getLocalTime(&t))return;
  char url[180];
  snprintf(url,sizeof(url),
    "http://api.aladhan.com/v1/timings/%02d-%02d-%04d"
    "?latitude=%s&longitude=%s&method=%d",
    t.tm_mday,t.tm_mon+1,t.tm_year+1900,
    PRAY_LAT,PRAY_LON,PRAY_METHOD);
  HTTPClient http; http.begin(url);
  if(http.GET()==200){
    // Use a filter to keep only what we need — saves RAM
    StaticJsonDocument<128> filter;
    filter["data"]["timings"]["Fajr"]    = true;
    filter["data"]["timings"]["Sunrise"] = true;
    filter["data"]["timings"]["Dhuhr"]   = true;
    filter["data"]["timings"]["Asr"]     = true;
    filter["data"]["timings"]["Maghrib"] = true;
    filter["data"]["timings"]["Isha"]    = true;
    StaticJsonDocument<512> doc;
    if(!deserializeJson(doc,http.getStream(),
                        DeserializationOption::Filter(filter))){
      JsonObject tim = doc["data"]["timings"];
      parsePrayTime(tim["Fajr"]   |"--:--", pFajr);
      parsePrayTime(tim["Sunrise"]|"--:--", pSunrise);
      parsePrayTime(tim["Dhuhr"]  |"--:--", pDhuhr);
      parsePrayTime(tim["Asr"]    |"--:--", pAsr);
      parsePrayTime(tim["Maghrib"]|"--:--", pMaghrib);
      parsePrayTime(tim["Isha"]   |"--:--", pIsha);
      Serial.println("Prayer times updated");
    }
  }
  http.end(); lastPrayFetch=millis();
}

// ---- Web server for notifications ---------------------------
// Serves a minimal HTML form; phone submits message via GET param
const char PAGE[] PROGMEM = R"rawhtml(
<!DOCTYPE html><html><head>
<meta name='viewport' content='width=device-width,initial-scale=1'>
<title>Notify</title>
<style>body{font-family:sans-serif;text-align:center;padding:30px;background:#111;color:#eee;}
input[type=text]{width:90%;padding:12px;font-size:18px;border-radius:8px;border:none;margin:12px 0;}
button{padding:14px 40px;font-size:18px;background:#00cc66;color:#000;border:none;border-radius:8px;cursor:pointer;}
</style></head><body>
<h2>&#128276; Send Notification</h2>
<form action='/notify'>
<input type='text' name='msg' placeholder='Type your message...' maxlength='60' autofocus>
<br><button type='submit'>Send to Display</button>
</form>
</body></html>
)rawhtml";

void handleRoot(){
  server.send_P(200,"text/html",PAGE);
}
void handleNotify(){
  if(server.hasArg("msg")){
    String m = server.arg("msg");
    m.trim();
    if(m.length()>0){
      strlcpy(notifMsg,m.c_str(),sizeof(notifMsg));
      notifActive  = true;
      notifStartMs = millis();
      oledScreen   = NOTIF_SCREEN;
      lastOledSw   = millis();
      Serial.print("Notif: "); Serial.println(notifMsg);
      server.send(200,"text/html",
        "<html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<style>body{font-family:sans-serif;text-align:center;padding:30px;"
        "background:#111;color:#eee;}</style></head>"
        "<body><h2>&#10003; Sent!</h2>"
        "<a href='/' style='color:#00cc66'>Send another</a></body></html>");
      return;
    }
  }
  server.sendHeader("Location","/"); server.send(302);
}

// ---- Notification via Serial (Wokwi simulation) -------------
void checkSerial(){
  if(!Serial.available()) return;
  char buf[64]; int n=0;
  while(Serial.available()&&n<63){
    char c=Serial.read();
    if(c=='\n'||c=='\r') break;
    buf[n++]=c;
  }
  // drain remaining
  while(Serial.available()) Serial.read();
  buf[n]='\0';
  if(n>0){
    strlcpy(notifMsg,buf,sizeof(notifMsg));
    notifActive=true; notifStartMs=millis();
    oledScreen=NOTIF_SCREEN; lastOledSw=millis();
    Serial.print("Notif set: "); Serial.println(notifMsg);
  }
}


// ---- Phone presence detection -------------------------------
// Scans ARP table built by ESP WiFi stack.
// When a device sends any packet on the LAN the router
// broadcasts its MAC; ESP captures it in the ARP cache.
// We walk the cache looking for the target MAC.
void checkPhonePresence(){
  if(WiFi.status()!=WL_CONNECTED) return;

  const char* target = PHONE_MAC;
  bool found = false;
  char foundIP[16] = "";

  // esp_wifi_ap_get_sta_list only works in AP mode.
  // In station mode we use the internal ARP table via
  // the lwIP netif directly.
  struct netif* nif = netif_list;
  while(nif){
    // walk etharp table
    for(int i=0;i<ARP_TABLE_SIZE;i++){
      ip4_addr_t* ipEntry = NULL;
      struct eth_addr* macEntry = NULL;
      const ip4_addr_t* ipR = NULL;
      // etharp_get_entry returns 1 if slot is valid
      if(etharp_get_entry(i, &ipR, &nif, &macEntry)){
        char macStr[18];
        snprintf(macStr,sizeof(macStr),"%02X:%02X:%02X:%02X:%02X:%02X",
          macEntry->addr[0],macEntry->addr[1],macEntry->addr[2],
          macEntry->addr[3],macEntry->addr[4],macEntry->addr[5]);
        if(strcasecmp(macStr,target)==0){
          found=true;
          snprintf(foundIP,sizeof(foundIP),"%s",ip4addr_ntoa(ipR));
        }
      }
    }
    nif=nif->next;
  }

  phoneHome = found;
  if(found) strlcpy(phoneIP,foundIP,sizeof(phoneIP));
  else       phoneIP[0]='\0';

  lastPhoneCheck=millis();
  Serial.print("Phone: "); Serial.println(phoneHome?"HOME":"AWAY");
  if(phoneHome){Serial.print("  IP: ");Serial.println(phoneIP);}
}

// ---- OLED helpers -------------------------------------------
void oledBigCentre(const char* s,int y,int size){
  oled.setTextSize(size);
  int16_t x1,y1; uint16_t tw,th;
  oled.getTextBounds(s,0,0,&x1,&y1,&tw,&th);
  oled.setCursor((OLED_W-(int)tw)/2,y);
  oled.print(s);
}

// ---- OLED screen 0: Battery ---------------------------------
void oledBattery(){
  int pct=readBat();
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1); oled.setCursor(0,0); oled.print("BATTERY");
  char buf[6]; snprintf(buf,sizeof(buf),"%d%%",pct);
  oledBigCentre(buf,16,3);
  oled.drawRect(4,50,120,10,SSD1306_WHITE);
  int fill=(int)(pct/100.0f*116.0f);
  if(fill>0) oled.fillRect(6,52,fill,6,SSD1306_WHITE);
  if(pct<=BATT_LOW){oled.setTextSize(1);oled.setCursor(28,52);oled.print("! LOW !");}
  oled.display();
}

// ---- OLED screen 1: Alarm -----------------------------------
void oledAlarm(){
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1); oled.setCursor(0,0); oled.print("ALARM");
  oled.setCursor(72,0);
  oled.print(almTriggered?"[ RINGING]":"[  ARMED ]");
  char abuf[6]; snprintf(abuf,sizeof(abuf),"%02d:%02d",ALARM_H,ALARM_M);
  oledBigCentre(abuf,16,3);
  oled.setTextSize(1); oled.setCursor(0,55);
  char now[8]; getTime(now);
  oled.print("Now: "); oled.print(now);
  oled.display();
}

// ---- OLED alarm ringing -------------------------------------
void oledRinging(){
  static bool flip=false; flip=!flip;
  oled.clearDisplay();
  if(flip){oled.fillRect(0,0,OLED_W,OLED_H,SSD1306_WHITE);oled.setTextColor(SSD1306_BLACK);}
  else oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(2); oled.setCursor(10,8); oled.print("! ALARM !");
  char abuf[6]; snprintf(abuf,sizeof(abuf),"%02d:%02d",ALARM_H,ALARM_M);
  oledBigCentre(abuf,30,3);
  oled.display();
}

// ---- OLED screen 2: Prayer times ----------------------------
void oledPrayer(){
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);

  // Title + current time
  oled.setCursor(0,0); oled.print("PRAYER TIMES");
  char now[8]; getTime(now);
  oled.setCursor(80,0); oled.print(now);

  // Draw divider
  oled.drawFastHLine(0,10,OLED_W,SSD1306_WHITE);

  // Two columns: name | time — 3 rows each side
  // Left column: Fajr, Dhuhr, Asr
  // Right column: Maghrib, Isha, Sunrise
  struct { const char* name; char* time; } prayers[6] = {
    {"Fajr",    pFajr},
    {"Dhuhr",   pDhuhr},
    {"Asr",     pAsr},
    {"Maghrib", pMaghrib},
    {"Isha",    pIsha},
    {"Sunrise", pSunrise},
  };

  // Find next prayer and highlight it
  char nowFull[8]; getTime(nowFull);
  int nextIdx=-1;
  for(int i=0;i<5;i++){  // only Fajr-Isha for next prayer
    if(strcmp(nowFull,prayers[i].time)<0){nextIdx=i;break;}
  }

  int y=14;
  for(int i=0;i<6;i++){
    int col = (i<3)?0:65;
    int row = y + (i%3)*17;
    bool isNext=(i==nextIdx);
    if(isNext){
      // Highlight next prayer with inverted box
      oled.fillRect(col,row-1,62,15,SSD1306_WHITE);
      oled.setTextColor(SSD1306_BLACK);
    } else {
      oled.setTextColor(SSD1306_WHITE);
    }
    oled.setCursor(col+1,row);   oled.print(prayers[i].name);
    oled.setCursor(col+38,row);  oled.print(prayers[i].time);
  }
  oled.display();
}

// ---- OLED screen 3: Phone presence -------------------------
void oledPhone(){
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1); oled.setCursor(0,0); oled.print("PHONE PRESENCE");
  oled.drawFastHLine(0,10,OLED_W,SSD1306_WHITE);

  if(phoneHome){
    // Big HOME
    oledBigCentre("HOME",14,2);
    // IP address
    oled.setTextSize(1); oled.setCursor(0,38);
    oled.print("IP: "); oled.print(phoneIP);
    // MAC small
    oled.setCursor(0,50); oled.print(PHONE_MAC);
  } else {
    oledBigCentre("AWAY",14,2);
    oled.setTextSize(1); oled.setCursor(10,42);
    oled.print("Not on network");
  }

  // Last check time
  oled.setTextSize(1); oled.setCursor(0,56);
  char now[8]; getTime(now);
  oled.print("Checked: "); oled.print(now);

  oled.display();
}

// ---- OLED screen 4: Notification ----------------------------
void oledNotif(){
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);

  // Header with bell icon (drawn as pixels)
  oled.fillRoundRect(0,0,OLED_W,12,2,SSD1306_WHITE);
  oled.setTextColor(SSD1306_BLACK);
  oled.setTextSize(1); oled.setCursor(4,2);
  oled.print("NOTIFICATION");
  oled.setTextColor(SSD1306_WHITE);

  // Remaining time bar at very bottom
  unsigned long elapsed=millis()-notifStartMs;
  int remaining=(int)((1.0f-(float)elapsed/NOTIF_DUR_MS)*120.0f);
  if(remaining>0) oled.fillRect(4,60,remaining,3,SSD1306_WHITE);

  // Message — word wrap manually within 128px, text size 1
  oled.setTextSize(1);
  int cx=0,cy=16,lineH=10;
  for(int i=0;notifMsg[i];){
    // find end of word
    int wend=i;
    while(notifMsg[wend]&&notifMsg[wend]!=' ') wend++;
    int wlen=wend-i;
    int wpx=wlen*6;  // approx width (6px per char at size 1)
    if(cx>0&&cx+wpx>OLED_W){cy+=lineH;cx=0;}
    if(cy>50) break;
    oled.setCursor(cx,cy);
    for(int k=i;k<wend;k++) oled.print(notifMsg[k]);
    cx+=wpx+6;
    i=wend; if(notifMsg[i]==' ')i++;
  }
  oled.display();
}

// ---- Alarm logic --------------------------------------------
void handleAlarm(){
  struct tm t; if(!getLocalTime(&t))return;
  if(!almTriggered&&t.tm_hour==ALARM_H&&t.tm_min==ALARM_M&&t.tm_sec<5){
    almTriggered=true; almStartMs=millis();
    Serial.println("ALARM!");
  }
  if(almTriggered&&millis()-almStartMs>=(unsigned long)ALARM_DUR_S*1000){
    almTriggered=false; Serial.println("Alarm stopped");
  }
}

// ---- OLED update --------------------------------------------
void updateOled(){
  handleAlarm();
  checkSerial();
  server.handleClient();

  // Notification timeout
  if(notifActive&&millis()-notifStartMs>=NOTIF_DUR_MS){
    notifActive=false; notifMsg[0]='\0';
    oledScreen=0; lastOledSw=millis();
  }

  if(almTriggered){oledRinging();return;}
  if(notifActive) {oledNotif();  return;}

  // Normal cycling 0-3 (4=notif, handled above)
  if(millis()-lastOledSw>=OLED_SW_MS){
    oledScreen=(oledScreen+1)%4;
    lastOledSw=millis();
  }
  switch(oledScreen){
    case 0: oledBattery(); break;
    case 1: oledAlarm();   break;
    case 2: oledPrayer();  break;
    case 3: oledPhone();   break;
  }
}

// ---- Matrix message -----------------------------------------
void buildMsg(){
  clen=0; addPad(NCOLS);
  char buf[24];
  getTime(buf); addTxt(buf);
  addPad(8); addTxt("---"); addPad(8);
  getDate(buf); addTxt(buf);
  addPad(8); addTxt("---"); addPad(8);
  if(wxOk){
    addTxt(wxCity); addPad(6);
    snprintf(buf,sizeof(buf),"%d~C",(int)wxTemp);    addTxt(buf);addPad(6);
    snprintf(buf,sizeof(buf),"FL %d~C",(int)wxFeels);addTxt(buf);addPad(6);
    snprintf(buf,sizeof(buf),"Hum %d%%",wxHum);      addTxt(buf);addPad(6);
    addTxt(wxDesc);
  } else { addTxt("Weather..."); }
  addPad(8); addTxt("---"); addPad(8);
  int pct=readBat();
  snprintf(buf,sizeof(buf),"Bat %d%%",pct); addTxt(buf);
  if(pct<=BATT_LOW){Serial.print("LOW BAT:");Serial.println(pct);}
  addPad(NCOLS);
}

void scrollWithOled(){
  uint8_t w[NCOLS];
  for(int o=0;o<clen;o++){
    for(int c=0;c<NCOLS;c++){int i=o+c;w[c]=(i<clen)?cbuf[i]:0;}
    showCols(w);
    if(o%10==0) updateOled();
    delay(SCROLL_MS);
  }
}

// ---- Setup --------------------------------------------------
void setup(){
  Serial.begin(115200);
  analogReadResolution(12);
  pinMode(PIN_BAT,INPUT);

  Wire.begin(PIN_SDA,PIN_SCL);
  oled.begin(SSD1306_SWITCHCAPVCC,OLED_ADDR);
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1); oled.setCursor(20,28);
  oled.print("Starting..."); oled.display();

  pinMode(PIN_CS,OUTPUT); digitalWrite(PIN_CS,HIGH);
  SPI.begin(PIN_CLK,-1,PIN_DIN,PIN_CS);
  SPI.setDataMode(SPI_MODE0); SPI.setBitOrder(MSBFIRST);
  SPI.setFrequency(1000000);
  mxInit(); mxClear();

  // Boot wipe
  uint8_t c[NCOLS]={};
  for(int i=0;i<NCOLS;i++){c[i]=0xFF;showCols(c);delay(25);}
  for(int i=NCOLS-1;i>=0;i--){c[i]=0;showCols(c);delay(25);}

  showSt("WiFi...");
  WiFi.begin(WIFI_SSID,WIFI_PASS);
  for(int i=0;i<30&&WiFi.status()!=WL_CONNECTED;i++) delay(500);

  if(WiFi.status()==WL_CONNECTED){
    showSt("Online"); delay(600);
    configTime(GMT_OFF,DST_OFF,NTP_SRV);
    showSt("NTP..."); delay(2000);
    showSt("Wx..."); fetchWx(); delay(400);
    fetchPrayer();
    checkPhonePresence();

    // Start web server
    server.on("/",       handleRoot);
    server.on("/notify", handleNotify);
    server.begin();
    Serial.print("Web server: http://");
    Serial.println(WiFi.localIP());
  } else {
    showSt("No WiFi"); delay(2000);
  }

  lastOledSw=millis();
}

// ---- Loop ---------------------------------------------------
void loop(){
  if(millis()-lastFetch   >=REFRESH_MS)    fetchWx();
  if(millis()-lastPrayFetch>=PRAY_REFRESH_MS) fetchPrayer();
  if(millis()-lastPhoneCheck>=PHONE_CHECK_MS) checkPhonePresence();
  buildMsg();
  scrollWithOled();
}
