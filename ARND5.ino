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
void startDisplays(){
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
void saturn(float t){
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
uint8_t scanPair(){
  uint8_t pair=0;
  for(int i=0;i<7;i++){
    int p=i+8;
    pinMode(p,OUTPUT_OPEN_DRAIN);
    digitalWrite(p,LOW);
    delayMicroseconds(45);
    for(int j=i+1;j<8;j++) if(!digitalRead(j+8)){
      if(pair){pinMode(p,INPUT_PULLUP);return 255;}
      pair=(1<<i)|(1<<j);
    }
    pinMode(p,INPUT_PULLUP);
    delayMicroseconds(45);
  }
  return pair;
}
uint8_t pressed(){
  static uint8_t raw=0,stable=0;
  static uint32_t changed=0;
  static bool armed=false;
  uint8_t v=scanPair();
  if(v!=raw){raw=v;changed=millis();}
  if(millis()-changed<30) return 0;
  if(!v) armed=true;
  if(stable==v) return 0;
  stable=v;
  bool accept=armed && v && v!=255;
  armed=false;
  return accept?v:0;
}
bool updatePlane(bool first){
  for(int p=1;p<=6;p++){
    pollKeys(); uint8_t *row=frame[layer][p], *old=previous[layer][p];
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


// Each segment crosses the physical layers at z = +/- 5.
void stroke3(float x,float y,float z,float u,float v,float w){
  int n=1+int(1.45f*fmaxf(fabsf(u-x),fabsf(v-y)));
  for(int i=0;i<=n;i++){
    float a=float(i)/n;
    point3(x+a*(u-x),y+a*(v-y),z+a*(w-z));
  }
}
void dot3(float x,float y,float z,int r){
  for(int i=-r;i<=r;i++) for(int j=-r;j<=r;j++)
    if(i*i+j*j<=r*r) point3(x+i,y+j,z);
}
void crystal(float t){
  float X[16],Y[16],Z[16];
  float a=t*.84f,b=.55f*t,c=.35f*sinf(t);
  for(int i=0;i<16;i++){
    float r=i<8?12:5+1.5f*sinf(2*t);
    float x=(i&1)?r:-r,y=(i&2)?r:-r,z=(i&4)?r:-r;
    float u=x*cosf(a)+z*sinf(a),w=z*cosf(a)-x*sinf(a);
    float v=y*cosf(b)-w*sinf(b);
    Z[i]=y*sinf(b)+w*cosf(b);
    float scale=82/(82-Z[i]);
    X[i]=(u*cosf(c)-v*sinf(c))*scale;
    Y[i]=(u*sinf(c)+v*cosf(c))*scale;
    for(int mask=1;mask<=8;mask*=2) if(i&mask){
      int j=i-mask;
      if(mask<8) stroke3(X[i],Y[i],Z[i],X[j],Y[j],Z[j]);
      else{
        float q=.5f+.5f*sinf(3*t+i*.75f);
        point3(X[i]+q*(X[j]-X[i]),Y[i]+q*(Y[j]-Y[i]),Z[i]+q*(Z[j]-Z[i]));
      }
    }
    if(i<8) dot3(X[i],Y[i],Z[i],1);
  }
}
void helix(float t){
  for(int i=0;i<384;i++){
    float x=i/3.f-64,a=x*.136f+t*1.85f;
    float h=4*sinf(.049f*x-t),y=14*cosf(a),z=14*sinf(a);
    for(int k=-1;k<=1;k+=2){
      point3(x,h+k*y,k*z);point3(x,h+k*y+1,k*z);
    }
    if(i%18==0){
      stroke3(x,h-y,-z,x,h+y,z);
      if((i/18+int(t*7))%7==0) dot3(x,h+y,z,2);
    }
  }
}
void spiral(float t){
  for(int i=0;i<138;i++){
    float q=fmodf(i*.618034f+.19f*t,1.f);
    for(int j=0;j<4;j++){
      float r=3+q*q*54,a=2.094395f*(i%3)+q*7-1.7f*t-.024f*j;
      float y=r*sinf(a);
      point3(r*cosf(a),.32f*y+3*sinf(t+q*5),.85f*y);
    }
  }
  for(int i=0;i<50;i++) point3(4*cosf(i*.13f),4*sinf(i*.13f),0);
}
void orrery(float t){
  for(int i=0;i<96;i++){
    float a=i*TWO_PI/96,r=6+1.4f*sinf(9*a+4*t);
    point3(r*cosf(a),r*sinf(a),0);
    point3(4*cosf(a),4*sinf(a),0);
  }
  for(int i=0;i<4;i++){
    float r=14+i*14,angle=t*1.8f/(1+i*.95f)+i*2.4f;
    for(int k=0;k<76;k++){
      float a=k*TWO_PI/76;
      point3(r*cosf(a),r*.29f*sinf(a)+.06f*r*cosf(a),r*sinf(a));
    }
    float x=r*cosf(angle),z=r*sinf(angle),y=.29f*z+.06f*x;
    dot3(x,y,z,i==2?3:2);
    if(i==2) dot3(x+7*cosf(t*3),y+4*sinf(t*3),z+6*sinf(t*3),1);
  }
}
void ocean(float t){
  for(int i=-5;i<=5;i++){
    for(int j=-54;j<=54;j++){
      float x=j+i*1.6f,y=i*2.45f+6*sinf(j*.095f+i*.61f-t*2)+3*cosf(j*.15f-i*.4f+t);
      if(i%4==0 || j%3==0) point3(x,y,i*3);
    }
  }
}
void warp(float t){
  float x=10*sinf(t*.7f),y=4*cosf(t*.8f);
  for(int i=0;i<124;i++){
    float a=i*2.399963f+t*.18f,q=fmodf(i*.754877f+t*.47f,1.f);
    float r=2+q*q*q*80,u=r*cosf(a),v=.48f*r*sinf(a);
    float l=.03f+.2f*q;
    stroke3(x+u,y+v,q*30-15,x+u*(1-l),y+v*(1-l),q*30-16);
  }
}
void rain(float t){
  for(int i=0;i<21;i++){
    float z=(i*7%21)-7;
    int top=int(fmodf(t*(11+z*.68f+i%5)+i*41,93.f))-28;
    for(int k=0;k<7;k++){
      int seed=(i*97+k*53+int(t*4))%127;
      for(int j=0;j<15;j++){
        int bit=(seed*37+j*71+j*j*3)%101;
        if(bit<53-k*6 || (k==0 && j>=12))
          point3(i*6-61+j%3,top-k*6+j/3,z);
      }
    }
  }
}
void pulse(float t){
  for(int i=0;i<480;i++){
    float v=1-(i+.5f)/240,r=sqrtf(1-v*v),a=i*2.399963f+t*.85f;
    float s=16+2.8f*sinf(3*t)+2.4f*cosf(5*a+7*v-2*t);
    float x=s*r*cosf(a),z=s*r*sinf(a);
    point3(x,s*v,z);
    if(i%31==0) stroke3(x,s*v,z,1.13f*x,1.13f*s*v,1.13f*z);
  }
}
void renderScene(int id,float t){
  memset(frame,0,sizeof frame);
  switch(id){
    case 1: crystal(t);break;
    case 2: saturn(t);break;
    case 3: helix(t);break;
    case 4: spiral(t);break;
    case 5: orrery(t);break;
    case 6: ocean(t);break;
    case 7: warp(t);break;
    case 8: rain(t);break;
    case 9: pulse(t);break;
  }
}
const char keys[]="123A456B789C*0#D";
char pending=0;
void pollKeys(){
  uint8_t v=pressed();
  if(v && !pending) for(int i=0;i<16;i++)
    if(v==((1<<(i/4))|(16<<(i%4)))) pending=keys[i];
}
bool slideshow=true,paused=false,blank=false,firstFrame=true;
int mode=1,brightness=69;
float speed=1,playTime=0,elapsed=0;
void handleButton(char k){
  if(k>='0' && k<='9'){
    slideshow=k=='0';mode=slideshow?1:k-'0';
    paused=blank=false;elapsed=playTime=0;
  }else if(k=='A') speed=fminf(3,speed+.25f);
  else if(k=='B') speed=fmaxf(.25f,speed-.25f);
  else if(k=='C') paused=!paused;
  else if(k=='D') blank=!blank;
  else if(k=='*'||k=='#'){
    brightness=constrain(brightness+(k=='#'?20:-20),5,255);
    uint8_t cmd[]={0x81,uint8_t(brightness)};
    for(layer=0;layer<3;layer++) if(active[layer]) sendBytes(0,cmd,2);
  }
  Serial.printf("Key %c | Scene %d | %.2fx | Contrast %d\n",k,mode,speed,brightness);
}
void setup(){
  startDisplays();
  for(int p=8;p<=15;p++) pinMode(p,INPUT_PULLUP);
  Serial.println("ARND-5 | 0 auto | 1-9 scenes | A/B speed | C pause | D hide | */# contrast");
}
void loop(){
  static uint32_t last=0;
  pollKeys();
  uint32_t now=millis();
  if(now-last<45){delay(1);return;}
  float dt=fminf(.25f,(now-last)*.001f);last=now;
  if(pending){handleButton(pending);pending=0;}
  if(!paused && !blank){
    elapsed+=dt; playTime+=dt*speed;
    if(slideshow && elapsed>=12){mode=mode%9+1;elapsed=playTime=0;}
  }
  if(blank) memset(frame,0,sizeof frame);
  else renderScene(mode,playTime);
  for(layer=0;layer<3;layer++) if(active[layer] && !updatePlane(firstFrame)){
    active[layer]=false;
    Serial.printf("OLED %d transfer failed. Reset to retry.\n",layer+1);
  }
  firstFrame=false;
}
