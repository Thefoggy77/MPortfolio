/*
 * Smart Clock + Weather — ESP32-C3 Super Mini
 * Display : MAX7219 8x32 (4 modules)
 * Version : v1.1b (battery sim)
 *
 * Pins:
 *   CLK->GPIO7  CS->GPIO20  DIN->GPIO8
 *   BAT->GPIO2  (pot: VCC=3V3, GND=GND, SIG=GPIO2)
 *   Turn pot LEFT=0%  RIGHT=100%
 *
 * Library: ArduinoJson v6 (Library Manager)
 */

#include <SPI.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>
#include <ArduinoJson.h>

// ---- Config -------------------------------------------------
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

// ---- Pins ---------------------------------------------------
#define PIN_CLK  7
#define PIN_CS  20
#define PIN_DIN  8
#define PIN_BAT  2

// ---- Display ------------------------------------------------
#define NCOLS  32
#define CBUF   320

// ---- MAX7219 registers --------------------------------------
#define R_D0  0x01
#define R_DC  0x09
#define R_IN  0x0A
#define R_SC  0x0B
#define R_SD  0x0C
#define R_DT  0x0F

// ---- Font 5x7 in flash --------------------------------------
static const uint8_t F[][5] PROGMEM = {
  {0x00,0x00,0x00,0x00,0x00},  // 0  spc
  {0x7C,0x12,0x12,0x12,0x7E},  // 1  a
  {0x7F,0x49,0x49,0x49,0x36},  // 2  b
  {0x3E,0x41,0x41,0x41,0x22},  // 3  c
  {0x7F,0x41,0x41,0x22,0x1C},  // 4  d
  {0x7F,0x49,0x49,0x49,0x41},  // 5  e
  {0x7F,0x09,0x09,0x09,0x01},  // 6  f
  {0x3E,0x41,0x49,0x49,0x7A},  // 7  g
  {0x7F,0x08,0x08,0x08,0x7F},  // 8  h
  {0x00,0x41,0x7F,0x41,0x00},  // 9  i
  {0x20,0x40,0x41,0x3F,0x01},  // 10 j
  {0x7F,0x08,0x14,0x22,0x41},  // 11 k
  {0x7F,0x40,0x40,0x40,0x40},  // 12 l
  {0x7F,0x02,0x0C,0x02,0x7F},  // 13 m
  {0x7F,0x04,0x08,0x10,0x7F},  // 14 n
  {0x3E,0x41,0x41,0x41,0x3E},  // 15 o
  {0x7F,0x09,0x09,0x09,0x06},  // 16 p
  {0x3E,0x41,0x51,0x21,0x5E},  // 17 q
  {0x7F,0x09,0x19,0x29,0x46},  // 18 r
  {0x46,0x49,0x49,0x49,0x31},  // 19 s
  {0x01,0x01,0x7F,0x01,0x01},  // 20 t
  {0x3F,0x40,0x40,0x40,0x3F},  // 21 u
  {0x1F,0x20,0x40,0x20,0x1F},  // 22 v
  {0x3F,0x40,0x38,0x40,0x3F},  // 23 w
  {0x63,0x14,0x08,0x14,0x63},  // 24 x
  {0x07,0x08,0x70,0x08,0x07},  // 25 y
  {0x61,0x51,0x49,0x45,0x43},  // 26 z
  {0x3E,0x51,0x49,0x45,0x3E},  // 27 0
  {0x00,0x42,0x7F,0x40,0x00},  // 28 1
  {0x72,0x49,0x49,0x49,0x46},  // 29 2
  {0x21,0x41,0x49,0x4D,0x33},  // 30 3
  {0x18,0x14,0x12,0x7F,0x10},  // 31 4
  {0x27,0x45,0x45,0x45,0x39},  // 32 5
  {0x3C,0x4A,0x49,0x49,0x31},  // 33 6
  {0x41,0x21,0x11,0x09,0x07},  // 34 7
  {0x36,0x49,0x49,0x49,0x36},  // 35 8
  {0x46,0x49,0x49,0x29,0x1E},  // 36 9
  {0x00,0x36,0x36,0x00,0x00},  // 37 :
  {0x06,0x09,0x09,0x06,0x00},  // 38 ~ (degree)
  {0x26,0x29,0x3E,0x29,0x26},  // 39 %
  {0x08,0x08,0x3E,0x08,0x08},  // 40 +
  {0x08,0x08,0x08,0x08,0x08},  // 41 -
};

// ---- Globals ------------------------------------------------
uint8_t cbuf[CBUF];
int     clen = 0;

float  wxTemp=0, wxFeels=0;
int    wxHum=0;
char   wxDesc[24] = "loading";
char   wxCity[20] = "---";
bool   wxOk = false;
unsigned long lastFetch = 0;

// ---- MAX7219 ------------------------------------------------
void mxAll(uint8_t r, uint8_t d) {
  digitalWrite(PIN_CS,LOW);
  for(int i=0;i<4;i++){SPI.transfer(r);SPI.transfer(d);}
  digitalWrite(PIN_CS,HIGH);
}
void mxRow(uint8_t row, uint8_t* rd) {
  digitalWrite(PIN_CS,LOW);
  for(int c=3;c>=0;c--){SPI.transfer(R_D0+row);SPI.transfer(rd[c]);}
  digitalWrite(PIN_CS,HIGH);
}
void mxInit() {
  mxAll(R_DT,0); mxAll(R_SC,7); mxAll(R_DC,0);
  mxAll(R_IN,BRIGHTNESS); mxAll(R_SD,1);
}
void mxClear() {
  uint8_t z[4]={};
  for(int r=0;r<8;r++) mxRow(r,z);
}
void showCols(uint8_t* c) {
  for(int row=0;row<8;row++){
    uint8_t rd[4]={};
    for(int ch=0;ch<4;ch++)
      for(int b=0;b<8;b++)
        if(c[ch*8+b]&(1<<(7-row))) rd[ch]|=(0x80>>b);
    mxRow(row,rd);
  }
}

// ---- Font ---------------------------------------------------
int ci(char c) {
  if(c==' ') return 0;
  if(c>='a'&&c<='z') return c-'a'+1;
  if(c>='A'&&c<='Z') return c-'A'+1;
  if(c>='0'&&c<='9') return c-'0'+27;
  if(c==':') return 37;
  if(c=='~') return 38;
  if(c=='%') return 39;
  if(c=='+') return 40;
  if(c=='-') return 41;
  return 0;
}
void addTxt(const char* s) {
  for(int i=0;s[i]&&clen<CBUF-7;i++){
    int x=ci(s[i]);
    for(int k=0;k<5;k++) cbuf[clen++]=pgm_read_byte(&F[x][k]);
    cbuf[clen++]=0;
  }
}
void addPad(int n){for(int i=0;i<n&&clen<CBUF-1;i++) cbuf[clen++]=0;}

// ---- Display ------------------------------------------------
void scroll() {
  uint8_t w[NCOLS];
  for(int o=0;o<clen;o++){
    for(int c=0;c<NCOLS;c++){int i=o+c; w[c]=(i<clen)?cbuf[i]:0;}
    showCols(w);
    delay(SCROLL_MS);
  }
}
void showSt(const char* msg) {
  uint8_t t[64]; int n=0;
  for(int i=0;msg[i]&&n<58;i++){
    int x=ci(msg[i]);
    for(int k=0;k<5;k++) t[n++]=pgm_read_byte(&F[x][k]);
    t[n++]=0;
  }
  uint8_t w[NCOLS]={};
  int off=(NCOLS-n)/2; if(off<0)off=0;
  for(int i=0;i<n&&off+i<NCOLS;i++) w[off+i]=t[i];
  showCols(w);
}

// ---- Battery ------------------------------------------------
int readBat() {
  long s=0;
  for(int i=0;i<4;i++){s+=analogRead(PIN_BAT);delay(2);}
  return constrain((int)(s/4*100/4095),0,100);
}

// ---- Time ---------------------------------------------------
void getTime(char* buf) {
  struct tm t;
  if(!getLocalTime(&t)){strcpy(buf,"00:00");return;}
  snprintf(buf,8,"%02d:%02d",t.tm_hour,t.tm_min);
}
void getDate(char* buf) {
  struct tm t;
  if(!getLocalTime(&t)){strcpy(buf,"no date");return;}
  const char* D[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
  const char* M[]={"Jan","Feb","Mar","Apr","May","Jun",
                   "Jul","Aug","Sep","Oct","Nov","Dec"};
  snprintf(buf,24,"%s %02d %s %04d",
    D[t.tm_wday],t.tm_mday,M[t.tm_mon],t.tm_year+1900);
}

// ---- Weather fetch ------------------------------------------
void fetchWx() {
  if(WiFi.status()!=WL_CONNECTED) return;
  char url[128];
  snprintf(url,sizeof(url),
    "http://api.openweathermap.org/data/2.5/weather"
    "?q=%s,%s&units=metric&appid=%s",
    OWM_CITY,OWM_CTRY,OWM_KEY);
  HTTPClient http;
  http.begin(url);
  if(http.GET()==200){
    StaticJsonDocument<512> doc;
    if(!deserializeJson(doc,http.getStream())){
      wxTemp  = doc["main"]["temp"]        | 0.0f;
      wxFeels = doc["main"]["feels_like"]  | 0.0f;
      wxHum   = doc["main"]["humidity"]    | 0;
      strlcpy(wxDesc,doc["weather"][0]["description"]|"---",sizeof(wxDesc));
      strlcpy(wxCity,doc["name"]|OWM_CITY,sizeof(wxCity));
      wxOk=true;
    }
  }
  http.end();
  lastFetch=millis();
}

// ---- Build message ------------------------------------------
void buildMsg() {
  clen=0;
  addPad(NCOLS);
  char buf[24];

  getTime(buf); addTxt(buf);
  addPad(8); addTxt("---"); addPad(8);

  getDate(buf); addTxt(buf);
  addPad(8); addTxt("---"); addPad(8);

  if(wxOk){
    addTxt(wxCity); addPad(6);
    snprintf(buf,sizeof(buf),"%d~C",(int)wxTemp);
    addTxt(buf); addPad(6);
    snprintf(buf,sizeof(buf),"FL %d~C",(int)wxFeels);
    addTxt(buf); addPad(6);
    snprintf(buf,sizeof(buf),"Hum %d%%",wxHum);
    addTxt(buf); addPad(6);
    addTxt(wxDesc);
  } else {
    addTxt("Weather...");
  }

  addPad(8); addTxt("---"); addPad(8);
  int pct=readBat();
  snprintf(buf,sizeof(buf),"Bat %d%%",pct);
  addTxt(buf);
  if(pct<=BATT_LOW){Serial.print("LOW BAT:");Serial.println(pct);}

  addPad(NCOLS);
}

// ---- Setup --------------------------------------------------
void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  pinMode(PIN_BAT,INPUT);
  pinMode(PIN_CS,OUTPUT);
  digitalWrite(PIN_CS,HIGH);
  SPI.begin(PIN_CLK,-1,PIN_DIN,PIN_CS);
  SPI.setDataMode(SPI_MODE0);
  SPI.setBitOrder(MSBFIRST);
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
  } else {
    showSt("No WiFi"); delay(2000);
  }
}

// ---- Loop ---------------------------------------------------
void loop() {
  if(millis()-lastFetch>=REFRESH_MS) fetchWx();
  buildMsg();
  scroll();
}
