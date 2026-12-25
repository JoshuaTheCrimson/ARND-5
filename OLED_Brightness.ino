#include <Wire.h>
const int sdaPin[]={1,4,6}, sclPin[]={2,5,7};
TwoWire *bus[]={&Wire,&Wire1,nullptr};
bool active[3]={};
uint8_t address[3],layer;
// Software I2C on GPIO6/7. HIGH releases the open-drain line.
void drive(int pin,bool high){
  digitalWrite(pin,high);
  delayMicroseconds(5);
}
bool raiseClock(){
  digitalWrite(7,HIGH);
  uint32_t start=micros();
  while(!digitalRead(7)) if(micros()-start>1500) return false;
  delayMicroseconds(5);
  return true;
}
bool pushByte(uint8_t value){
  for(int bit=7;bit>=0;--bit){
    drive(6,(value>>bit)&1);
    if(!raiseClock()) return false;
    drive(7,LOW);
  }
  drive(6,HIGH);
  if(!raiseClock()) return false;
  bool ack=!digitalRead(6);
  drive(7,LOW);
  return ack;
}
bool sendBytes(uint8_t mode,const uint8_t *p,size_t n){
  TwoWire *w=bus[layer];
  if(w){
    w->beginTransmission(address[layer]);
    if(n){w->write(mode);w->write(p,n);}
    return w->endTransmission()==0;
  }
  if(!raiseClock() || !digitalRead(6)) return false;
  drive(6,LOW);drive(7,LOW);
  bool ok=pushByte(address[layer]<<1);
  if(ok && n) ok=pushByte(mode);
  for(size_t i=0;ok && i<n;i++) ok=pushByte(p[i]);
  drive(7,LOW);drive(6,LOW);
  bool stopOK=raiseClock();
  drive(6,HIGH);
  return ok && stopOK;
}
#include <math.h>
uint8_t pixels[8][128];


bool clearAndLabel(bool full){
  // After clearing the whole panel, update only the central 48x48.
  int start=full?0:40, end=full?128:88;
  for(int p=full?0:1;p<(full?8:7);++p){
    uint8_t cmd[]={uint8_t(0xB0+p),uint8_t(start&15),uint8_t(16+(start>>4))};
    if(!sendBytes(0,cmd,3)) return false;
    for(int x=start;x<end;x+=16)
      if(!sendBytes(0x40,&pixels[p][x],16)) return false;
  }
  return true;
}

void edge(int x,int y,int u,int v){
  int dx=abs(u-x),dy=-abs(v-y),err=dx+dy;
  while(true){
    if(x>=0 && x<128 && y>=0 && y<64) pixels[y/8][x]|=1<<(y%8);
    if(x==u && y==v) break;
    int e=2*err;
    if(e>=dy){err+=dy;x+=x<u?1:-1;}
    if(e<=dx){err+=dx;y+=y<v?1:-1;}
  }
}


bool startPanel(){
  int d=sdaPin[layer],c=sclPin[layer];
  Serial.printf("OLED %d SDA=%d SCL=%d: ",layer+1,d,c);
  pinMode(d,INPUT_PULLUP);pinMode(c,INPUT_PULLUP);
  delay(5);
  if(!digitalRead(d)||!digitalRead(c)){
    Serial.printf("idle fault SDA=%d SCL=%d\n",digitalRead(d),digitalRead(c));
    return false;
  }
  if(bus[layer]){
    if(!bus[layer]->begin(d,c,100000)){Serial.println("bus start failed");return false;}
    bus[layer]->setTimeOut(30);
  }else{
    for(int pin : {6,7}){
      pinMode(pin,OUTPUT_OPEN_DRAIN|PULLUP);
      digitalWrite(pin,HIGH);
    }
    delay(2);
  }
  for(address[layer]=0x3C;address[layer]<=0x3D;address[layer]++)
    if(sendBytes(0,nullptr,0)) break;
  if(address[layer]>0x3D){Serial.println("no response at 0x3C/0x3D");return false;}
  Serial.printf("0x%02X ",address[layer]);
  const uint8_t config[]={0xAE,0xD5,0x80,0xA8,63,0xD3,0,0x40,0xA1,0xC8,0xDA,0x12,0x81,0x45,0xA4,0xA6,0x20,2};
  uint8_t on=0xAF;
  memset(pixels,0,sizeof pixels);
  // Large seven-segment layer number
  const int mask[]={6,91,79};
  const int seg[][4]={{54,12,74,12},{74,12,74,32},{74,32,74,52},{54,52,74,52},{54,32,54,52},{54,12,54,32},{54,32,74,32}};
  for(int i=0;i<7;i++) if(mask[layer]&(1<<i)){
    const int *s=seg[i];
    for(int k=-1;k<=1;k++) edge(s[0]+k,s[1]+k,s[2]+k,s[3]+k);
  }
  bool ok=sendBytes(0,config,sizeof config)&&clearAndLabel(true)&&sendBytes(0,&on,1);
  Serial.println(ok?"OK":"initialization failed");
  return ok;
}
void setup(){
  Serial.begin(115200);
  delay(1800);
  for(layer=0;layer<3;layer++) active[layer]=startPanel();
  delay(1500);
}

// One world, z positive towards the viewer. Index order: front, middle, rear.
uint8_t frame[3][8][128], previous[3][8][128];
const int offsetX[3]={0,0,0}, offsetY[3]={0,0,0};
void point3(float x,float y,float z){
  int plane=z>5?0:z<-5?2:1;
  int u=lroundf(64+x)+offsetX[plane],v=lroundf(32+y)+offsetY[plane];
  if(u>=0 && u<128 && v>=8 && v<56)
    frame[plane][v/8][u]|=1<<(v&7);
}
float tiltC,tiltS,pitchC,pitchS;
void planet(float x,float y,float z){
  float h=y*pitchC+z*pitchS;
  point3(x*tiltC+h*tiltS,h*tiltC-x*tiltS,z*pitchC-y*pitchS);
}
void scene(float t){
  memset(frame,0,sizeof frame);
  float tilt=.29f+.095f*sinf(.45f*t),pitch=.27f+.095f*cosf(.61f*t);
  tiltC=cosf(tilt);tiltS=sinf(tilt);pitchC=cosf(pitch);pitchS=sinf(pitch);
  // Globe meridians and latitude circles
  for(int j=0;j<5;j++){
    float lon=t*.58f+j*PI/5, c=cosf(lon),s=sinf(lon);
    float lat=(j-2)*.51f,r=14*cosf(lat),h=14*sinf(lat);
    for(int i=0;i<180;i++){
      float a=i*TWO_PI/180,x=cosf(a),y=sinf(a);
      planet(14*x*c,14*y,14*x*s);
      planet(r*x,h,r*y);
    }
  }
  // Rings split naturally between near and far glass.
  for(int i=0;i<420;i++){
    float a=TWO_PI*i/420, x=cosf(a),z=sinf(a);
    planet(31*x,0,31*z);
    if((i+int(15*t))%14<8) planet(36*x,0,36*z);
  }
  // A small moon with a fading dotted trail
  for(int k=0;k<12;k++){
    float a=1.12f*t-k*.046f;
    float x=43*cosf(a),z=43*sinf(a);
    if(k) planet(x,0,z);
    else for(int u=-2;u<=2;u++) for(int v=-2;v<=2;v++)
      if(u*u+v*v<=5) planet(x+u,v,z);
  }
  for(int i=0;i<16;i++){
    int x=(i%2?1:-1)*(40+(i*17)%22),y=(i*23)%39-19;
    point3(x,y,-20);
    if(sinf(2*t+i*7)>.91f) for(int k=-1;k<=1;k++){
      point3(x+k,y,-20);point3(x,y+k,-20);
    }
  }
}
bool updatePlane(bool first){
  for(int p=1;p<=6;p++){
    uint8_t *row=frame[layer][p], *old=previous[layer][p];
    int left=0,right=127;
    if(!first){
      while(left<128 && row[left]==old[left]) left++;
      if(left==128) continue;
      while(right>left && row[right]==old[right]) right--;
    }
    uint8_t cmd[]={uint8_t(0xB0+p),uint8_t(left&15),uint8_t(16+(left>>4))};
    if(!sendBytes(0,cmd,3)) return false;
    for(int x=left;x<=right;x+=24){
      int n=right-x+1;
      if(!sendBytes(0x40,row+x,n>24?24:n)) return false;
    }
    memcpy(old,row,128);
  }
  return true;
}
void cycleContrast(uint32_t now){
  static const uint8_t levels[]={5,25,50,100,150,200,255};
  static uint32_t last=0;
  static int step=-1;
  if(step>=0 && now-last<1500) return;
  last=now;
  step=(step+1)%7;
  uint8_t cmd[]={0x81,levels[step]};
  Serial.printf("Contrast %d/255\n",levels[step]);
  for(layer=0;layer<3;layer++){
    if(active[layer] && !sendBytes(0,cmd,sizeof cmd)){
      Serial.printf("OLED %d contrast command failed\n",layer+1);
    }
  }
}

void loop(){
  static bool first=true;
  uint32_t now=millis();
  cycleContrast(now);
  scene(now*.001f);
  for(layer=0;layer<3;layer++) if(active[layer] && !updatePlane(first)){
    active[layer]=false;
    Serial.printf("OLED %d transfer failed, reset to retry\n",layer+1);
  }
  first=false;
  delay(2);
  while(millis()-now<45) delay(1);
}

