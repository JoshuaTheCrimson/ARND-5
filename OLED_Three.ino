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


bool refreshCube(bool full){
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
  bool ok=sendBytes(0,config,sizeof config)&&refreshCube(true)&&sendBytes(0,&on,1);
  Serial.println(ok?"OK":"initialization failed");
  return ok;
}
void setup(){
  Serial.begin(115200);
  delay(1800);
  for(layer=0;layer<3;layer++) active[layer]=startPanel();
  delay(4000);
}
void animatePanel(uint32_t now){
  float a=now*0.001f+layer*0.7f,b=a*0.63f;
  float ca=cosf(a),sa=sinf(a),cb=cosf(b),sb=sinf(b);
  int X[8],Y[8];
  memset(pixels,0,sizeof pixels);
  for(int i=0;i<8;i++){
    float x=(i&1)?1:-1,y=(i&2)?1:-1,z=(i&4)?1:-1;
    float rx=x*ca+z*sa,rz=z*ca-x*sa;
    float scale=72/(6+rz*cb+y*sb);
    X[i]=lroundf(63.5f+scale*rx);
    Y[i]=lroundf(31.5f+scale*(y*cb-rz*sb));
    for(int bit=1;bit<=4;bit*=2)
      if(i&bit) edge(X[i],Y[i],X[i-bit],Y[i-bit]);
  }

  if(!refreshCube(false)){
    active[layer]=false;
    Serial.printf("OLED %d transfer failed, disabled until reset\n",layer+1);
  }
}
void loop(){
  uint32_t now=millis();
  for(layer=0;layer<3;layer++) if(active[layer]) animatePanel(now);
  delay(2);
  while(millis()-now<40) delay(1);
}
