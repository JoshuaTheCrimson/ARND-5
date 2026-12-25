#include <Wire.h>
uint8_t addr;
bool sendBytes(uint8_t mode, const uint8_t *p, size_t n) {
  Wire.beginTransmission(addr);
  Wire.write(mode);
  Wire.write(p,n);
  return Wire.endTransmission()==0;
}
#include <math.h>
uint8_t pixels[8][128];
bool ready=false;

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

void setup(){
  Serial.begin(115200);
  delay(1800);
  if(!Wire.begin(1,2,100000)){Serial.println("I2C start failed");return;}
  for(addr=0x3C;addr<=0x3D;++addr){
    Wire.beginTransmission(addr);
    if(Wire.endTransmission()==0) break;
  }
  if(addr>0x3D){Serial.println("OLED not found");return;}
  const uint8_t config[]={0xAE,0xD5,0x80,0xA8,63,0xD3,0,0x40,0xA1,0xC8,0xDA,0x12,0x81,0x45,0xA4,0xA6,0x20,2};
  uint8_t on=0xAF;
  ready=sendBytes(0,config,sizeof config)&&refreshCube(true)&&sendBytes(0,&on,1);
  Serial.println(ready?"Cube started":"OLED initialization failed");
}

void loop(){
  if(!ready){delay(500);return;}
  uint32_t now=millis();
  float a=now*0.001f,b=a*0.63f;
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
  if(!refreshCube(false)){Serial.println("Transfer failed");delay(500);return;}
  static unsigned long last=0,frames=0;
  ++frames;
  if(now-last>=2000){
    Serial.printf("%.1f FPS\n",frames*1000.0/(now-last));
    frames=0;last=now;
  }
  while(millis()-now<40) delay(1);
}
