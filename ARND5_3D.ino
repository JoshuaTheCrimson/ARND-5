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

// Coordinates are centred. Near +10, stage 0, far -10.

// Object space: X length, Y down, Z width. Rotate, pitch and project each edge.
// The perspective-correct depth at each sample selects one physical panel.
float cy3,sy3,cp3,sp3,mag3;
void beam(float x,float y,float z,float a,float b,float c){
  float d=z*cy3+x*sy3,e=c*cy3+a*sy3;
  float nearZ=d*cp3-y*sp3,farZ=e*cp3-b*sp3;
  float k=1/(145-nearZ),m=1/(145-farZ);
  float u=(x*cy3-z*sy3)*145*mag3*k,v=(y*cp3+d*sp3)*145*mag3*k;
  float du=(a*cy3-c*sy3)*145*mag3*m-u,dv=(b*cp3+e*sp3)*145*mag3*m-v;
  int n=1+int(1.5f*fmaxf(fabsf(du),fabsf(dv)));
  for(int i=0;i<=n;i++){
    float f=float(i)/n,depth=145-1/(k+(m-k)*f);
    point3(u+du*f,v+dv*f,depth);
  }
}
// A tapered rectangular solid with independent roof heights at each end.
void loft(float x,float a,float y,float b,float base,float w,float r){
  for(int s=-1;s<=1;s+=2){
    beam(x,y,s*w,a,b,s*r);beam(x,base,s*w,a,base,s*r);
    beam(x,y,s*w,x,base,s*w);beam(a,b,s*r,a,base,s*r);
  }
  beam(x,y,-w,x,y,w);beam(a,b,-r,a,b,r);
  beam(x,base,-w,x,base,w);beam(a,base,-r,a,base,r);
}
void rim(float x,float y,float z,float r,float t){
  for(int i=0;i<20;i++){
    float a=i*PI/10,b=(i+1)*PI/10;
    beam(x+r*cosf(a),y+r*sinf(a),z,x+r*cosf(b),y+r*sinf(b),z);
    if(i%5==0) beam(x,y,z,x+r*cosf(a+t),y+r*sinf(a+t),z);
  }
}
void coupe(float t){
  loft(-34,32,-3,0,6,11,10);
  loft(-20,-11,-2,-11,-2,10,8);
  loft(-11,5,-11,-11,-2,8,8);
  loft(5,18,-11,-1,-1,8,10);
  for(int s=-1;s<=1;s+=2){
    rim(-22,6,s*12,6,5*t);rim(22,6,s*12,6,5*t);
    beam(-29,-3,s*9,-30,-8,s*9);
    beam(32,2,s*4,32,2,s*9);
    beam(-3,-11,s*8,-3,-2,s*10);
  }
  beam(-30,-8,-14,-30,-8,14);beam(32,5,-7,32,5,7);
}
void manta(float t){
  // A flexible shark with elliptical ribs, a swept tail and paired fins.
  for(int i=0;i<16;i++){
    float x=32-i*4,a=x-4,r=8*sinf(PI*i/18),b=8*sinf(PI*(i+1)/18);
    float z=sin(t*4+i*.34f)*i*i*.031f,c=sin(t*4+(i+1)*.34f)*(i+1)*(i+1)*.031f;
    for(int j=0;j<8;j++){
      float h=j*PI/4;
      if(j%2==0) beam(x,r*cosf(h),z+r*sinf(h),a,b*cosf(h),c+b*sinf(h));
      if(i==5||i==11) beam(x,r*cosf(h),z+r*sinf(h),x,r*cosf(h+PI/4),z+r*sinf(h+PI/4));
    }
    if(i==15) for(int s=-1;s<=1;s+=2){
      beam(a,b*s,c,-40,13*s,c*1.6f);beam(-40,13*s,c*1.6f,-35,0,c*1.25f);
    }
  }
  beam(4,-7,0,-7,-17,0);beam(-7,-17,0,-10,-7,0);
  for(int s=-1;s<=1;s+=2){
    beam(8,3,6*s,-9,7,21*s);beam(-9,7,21*s,-3,4,6*s);
    beam(20,-2,4*s,22,-2,4*s);
  }
}
void loco(float t){
  loft(-29,28,2,2,5,9,9);loft(-28,-10,-14,-14,2,9,9);
  loft(-10,24,-7,-7,2,7,7);loft(14,20,-14,-14,-7,4,4);
  for(int s=-1;s<=1;s+=2){
    for(int i=0;i<4;i++) rim(-21+14*i,8,10*s,5,t*4);
    beam(-21+3*cosf(4*t),8+3*sinf(4*t),11*s,21+3*cosf(4*t),8+3*sinf(4*t),11*s);
    beam(-24,-10,s*9,-14,-10,s*9);beam(-24,-10,s*9,-24,-4,s*9);
    beam(-14,-10,s*9,-14,-4,s*9);beam(-24,-4,s*9,-14,-4,s*9);
  }
}
void propPlane(float t){
  loft(-33,9,0,-5,4,2,6);loft(9,25,-5,-3,4,6,4);
  loft(-5,8,-1,-1,1,34,34);loft(-30,-23,0,0,1,13,13);
  beam(-33,1,0,-32,-10,0);beam(-32,-10,0,-22,0,0);
  for(int j=0;j<3;j++){
    float h=t*8+j*TWO_PI/3;
    beam(26,0,0,26,14*cosf(h),14*sinf(h));
    beam(26,14*cosf(h),14*sinf(h),26,9*cosf(h+.2f),9*sinf(h+.2f));
  }
}
void wings3(float t){
  beam(-15,0,0,14,0,0);
  for(int s=-1;s<=1;s+=2){
    beam(13,0,0,21,-3,s*6);
    for(int j=-1;j<=1;j+=2){
      float flap=.31f+.58f*sinf(3*t+j*.28f);
      for(int i=0;i<32;i++){
        float a=i*PI/16,b=(i+1)*PI/16;
        float r=(14+12*cosf(a))*(1+j*.18f),q=(14+12*cosf(b))*(1+j*.18f);
        float x=j*(6+.43f*r)+11*sinf(a),u=j*(6+.43f*q)+11*sinf(b);
        beam(x,-r*sinf(flap)+4,s*r*cosf(flap),u,-q*sinf(flap)+4,s*q*cosf(flap));
        if(i%8==0) beam(j*4,0,0,x,-r*sinf(flap)+4,s*r*cosf(flap));
      }
    }
  }
}
void mill3(float t){
  loft(-9,9,-8,-8,17,8,8);
  for(int s=-1;s<=1;s+=2) for(int j=-1;j<=1;j+=2)
    beam(s*9,-8,j*8,0,-17,0);
  beam(0,-4,0,0,-4,12);
  for(int j=0;j<4;j++){
    float a=j*PI/2+t*1.7f,x=cosf(a),y=sinf(a);
    beam(0,-4,12,17*x,17*y-4,12);
    beam(17*x,17*y-4,12,17*x-4*y,17*y-4+4*x,12);
    beam(17*x-4*y,17*y-4+4*x,12,6*x,6*y-4,12);
  }
}
void ship3(float t){
  for(int s=-1;s<=1;s+=2){
    beam(-29,7,s*10,12,7,s*10);beam(12,7,s*10,33,7,0);
    beam(-29,7,s*10,-21,15,0);beam(12,7,s*10,18,15,0);
    beam(18,15,0,33,7,0);
  }
  beam(-29,7,-10,-29,7,10);beam(-21,15,0,18,15,0);
  beam(-4,7,0,-4,-20,0);
  for(int j=-1;j<=1;j+=2){
    float a=-4+j*21,b=j*6+3*sinf(2*t);
    beam(-4,-18,0,a,4,b);beam(a,4,b,-4,4,0);
    beam(-4,-9,0,a,4,b);
  }
}
void keep3(float t){
  loft(-15,15,0,0,13,13,13);
  for(int i=-1;i<=1;i+=2) for(int j=-1;j<=1;j+=2){
    float x=15*i,z=13*j;
    for(int k=0;k<4;k++){
      float a=PI*.25f+k*PI/2,b=a+PI/2,u=x+6*cosf(a),v=z+6*sinf(a);
      beam(u,-8,v,u,13,v);beam(u,-8,v,x,-17,z);
      beam(u,-8,v,x+6*cosf(b),-8,z+6*sinf(b));
    }
  }
  beam(0,0,0,0,-19,0);beam(0,-19,0,10,-16,4*sinf(t*4));beam(10,-16,4*sinf(t*4),0,-13,0);
}
void carnival(float t){
  for(int s=-1;s<=1;s+=2){
    rim(0,-2,6*s,17,t*.55f);
    for(int j=-1;j<=1;j+=2) beam(0,-2,6*s,12*j,20,9*s);
  }
  for(int i=0;i<10;i++){
    float a=t*.55f+i*PI/5,x=17*cosf(a),y=17*sinf(a)-2;
    beam(x,y,-6,x,y,6);beam(x,y,-2,x,y+4,-2);
    beam(x-2,y+4,-2,x+2,y+4,-2);beam(x-2,y+4,2,x+2,y+4,2);
    beam(x,y,2,x,y+4,2);
  }
}
void renderScene(int id,float t){
  memset(frame,0,sizeof frame);
  float yaw=.42f+t*.52f,pitch=.29f+.09f*sinf(t*1.3f);
  mag3=1;
  if(id==1) mag3=1.0f,pitch=.25f+.05f*sinf(t);
  if(id==2){mag3=.88f;pitch=.15f;}
  if(id==3) mag3=.93f;
  if(id==4){pitch=.34f+.08f*sinf(t);mag3=.85f;}
  if(id==5){pitch=.66f;mag3=.61f;}
  if(id==6||id==8) mag3=.87f;
  if(id==7){pitch=.19f+.07f*sinf(2*t);mag3=.9f;}
  if(id==9) mag3=.9f;
  cy3=cosf(yaw);sy3=sinf(yaw);cp3=cosf(pitch);sp3=sinf(pitch);
  switch(id){
    case 1:coupe(t);break;
    case 2:manta(t);break;
    case 3:loco(t);break;
    case 4:propPlane(t);break;
    case 5:wings3(t);break;
    case 6:mill3(t);break;
    case 7:ship3(t);break;
    case 8:keep3(t);break;
    case 9:carnival(t);break;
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




