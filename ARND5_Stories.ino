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
void ln(float x,float y,float u,float v,float z){
  int n=1+int(fmaxf(fabsf(u-x),fabsf(v-y)));
  for(int i=0;i<=n;i++) point3(x+(u-x)*i/n,y+(v-y)*i/n,z);
}
void oval(float x,float y,float a,float b,float z){
  int n=int(8*fmaxf(a,b))+6;
  for(int i=0;i<n;i++) point3(x+a*cosf(i*TWO_PI/n),y+b*sinf(i*TWO_PI/n),z);
}
void box2(float x,float y,float w,float h,float z){
  ln(x,y,x+w,y,z);ln(x,y+h,x+w,y+h,z);
  ln(x,y,x,y+h,z);ln(x+w,y,x+w,y+h,z);
}
void path2(float x,float y,float z,const int *a,int count){
  for(int k=2;k<count;k+=2) ln(x+a[k-2],y+a[k-1],x+a[k],y+a[k+1],z);
}
#define TRACE(x,y,z,a) path2(x,y,z,a,sizeof(a)/sizeof(int))
void wheel(float x,float y,float t){
  oval(x,y,6,6,0);oval(x,y,4,4,10);
  for(int i=0;i<5;i++) ln(x,y,x+4*cosf(t+i*1.257f),y+4*sinf(t+i*1.257f),10);
}
void hills(float t){
  for(int i=-64;i<64;i++){
    float a=i+t*9;
    point3(i,-12+3*sinf(.1f*a)+2*cosf(.18f*a),-10);
  }
}
void roadster(float t){
  hills(t);float x=9*sinf(1.3f*t),y=1+sinf(9*t)*.6f;
  const int body[]={-39,6,-39,-2,-25,-4,-11,-11,7,-11,21,-4,34,-2,40,3,40,7,32,8,29,2,20,2,16,8,-16,8,-19,2,-29,2,-32,8,-39,6};
  const int glass[]={-19,-4,-10,-9,5,-9,15,-4,-19,-4};
  TRACE(x,y,0,body);TRACE(x,y,10,glass);
  ln(x-5,y-9,x-5,y-4,10);ln(x-14,y+5,x+12,y,10);
  ln(x-39,y-2,x-42,y-7,0);ln(x-45,y-7,x-33,y-7,0);
  ln(x+32,y,x+37,y+2,10);ln(x-38,y,x-32,y,10);
  for(int i=-1;i<=1;i+=2) wheel(x+i*24,9,t*8);
  ln(-64,16,63,16,0);
  for(int i=0;i<6;i++){
    float a=64-fmodf(i*25+90*t,150.f);
    ln(a,21,a+13,21,10);ln(x-42-i%3*4,i*3-4,x-51-i%3*4,i*3-4,0);
  }
}
void reef(float t){
  for(int i=-64;i<64;i++) point3(i,-21+1.5f*sinf(i*.25f+t*3),-10);
  for(int i=0;i<12;i++){
    float a=(i*37%119)-60;
    oval(a+2*sinf(t+i),24-fmodf(i*19+t*9,50.f),1+i%2,1+i%2,-10);
  }
  float x=10*sinf(t),y=3*cosf(t),b=6*sinf(t*4);
  const int fish[]={-30,0,-10,-6,-6,-16,2,-7,20,-5,33,0,27,2,14,2,22,5,11,8,3,8,-9,15,-5,7,-30,2};
  TRACE(x,y,0,fish);
  ln(x-30,y,x-42,y-11+b,0);ln(x-42,y-11+b,x-37,y+b,0);
  ln(x-37,y+b,x-42,y+10+b,0);ln(x-42,y+10+b,x-30,y+2,0);
  oval(x+18,y-2,1,1,10);
  for(int i=0;i<3;i++) ln(x+5+i*3,y-2,x+4+i*3,y+3,10);
  for(int i=0;i<12;i++) for(int j=0;j<9+i%5*3;j++)
    point3((i<6?-59:27)+i%6*6+3*sinf(t+j*.26f+i),23-j,10);
}
void expressTrain(float t){
  hills(t);
  for(int i=0;i<6;i++) oval(24-i*9-fmodf(t*12,9.f),-16-i+2*sinf(t*3+i),2+i*.5f,2+i*.35f,-10);
  box2(-34,-11,25,15,0);box2(-31,-8,8,7,10);box2(-20,-8,8,7,10);
  ln(-37,-12,-6,-12,0);box2(-9,-6,41,10,0);box2(19,-12,7,6,0);
  ln(17,-13,28,-13,0);box2(1,-10,7,4,0);box2(-36,4,72,2,0);
  for(int i=0;i<4;i++) wheel(i*16-26,12,t*6);
  ln(-26+3*cosf(6*t),12+3*sinf(6*t),22+3*cosf(6*t),12+3*sinf(6*t),10);
  ln(33,6,44,17,0);ln(44,17,32,17,0);ln(-64,19,63,19,0);
  for(int i=0;i<15;i++){float x=64-fmodf(t*58+i*10,150.f);ln(x,20,x-4,23,10);}
}
void storm(float t){
  for(int i=0;i<15;i++){
    float x=i*9-64,h=5+i*13%17;
    box2(x,22-h,8,h,-10);
    for(int k=0;k<h-2;k+=4) ln(x+2+k%3,24-h+k,x+3+k%3,24-h+k,-10);
  }
  for(int i=0;i<7;i++) oval(i*21-63,-22+2*sinf(t+i),13,5,0);
  float u=fmodf(t,2.4f),x=32*sinf(int(t/2.4f)*7+1);
  if(u<1.55f){
    const int bolt[]={0,-18,-11,-4,-4,-4,-13,10,4,-8,-3,-8,3,-18};
    TRACE(x,0,0,bolt);
  }
  for(int i=0;i<40;i++){
    float y=fmodf(i*31+53*t,54.f)-27,a=i*53%136-64-y*.23f;
    ln(a,y,a-1,y+3,10);
  }
}
void butterfly(float t){
  float flap=.24f+.76f*fabsf(cosf(3*t)),h=3*sinf(t*2);
  for(int k=-1;k<=1;k+=2){
    for(int i=0;i<270;i++){
      float a=i*TWO_PI/270,r=1+.23f*cosf(3*a);
      float x=k*(18+17*cosf(a))*flap*r,y=h+17*sinf(a)*r;
      point3(x,y,0);point3(x*.71f,h+(y-h)*.72f,-10);
    }
    oval(k*20*flap,h-8,5*flap,4,10);oval(k*15*flap,h+9,3*flap,3,10);
    ln(0,h-6,k*6,h-14,10);oval(k*7,h-14,1,1,10);
    for(int i=0;i<7;i++) point3(k*(40+i*3+2*sinf(t+i)),22-fmodf(i*13+t*8,44.f),-10);
  }
  oval(0,h,2,10,10);
}
void runner(float t){
  hills(t);
  float x=-23,d=105-fmodf(t*56,150.f),jump=fmaxf(0,1-fabsf(d-x)/32),y=11-19*sinf(jump*1.57f);
  ln(-64,19,63,19,0);
  for(int i=0;i<9;i++){
    float a=64-fmodf(i*16+t*56,144.f);
    ln(a,22,a+6,22,10);
  }
  box2(d-4,9,8,9,10);ln(d-4,9,d+4,18,10);ln(d+4,9,d-4,18,10);
  box2(x-4,y-16,10,8,0);ln(x+1,y-13,x+6,y-13,10);ln(x+1,y-12,x+6,y-12,10);
  box2(x-5,y-7,8,7,0);box2(x-9,y-7,3,6,0);
  for(int k=-1;k<=1;k+=2){
    float a=k*7*sinf(11*t);
    ln(x,y,x+a,y+6-fabsf(a)*.5f,0);ln(x+a,y+6-fabsf(a)*.5f,x+a+3,y+6-fabsf(a)*.5f,0);
    ln(x,y-6,x-a,y-3,10);
  }
  for(int i=0;i<4;i++) oval(d+i*12,-5-6*sinf(i),2,3,-10);
}
void regatta(float t){
  oval(35,-10,9,9,-10);
  for(int i=0;i<4;i++){
    float a=55-fmodf(19*i+8*t,120.f),b=-17+i%2*5;
    ln(a,b,a+4,b+2,-10);ln(a+4,b+2,a+8,b,-10);
  }
  float x=6*sinf(t),y=2*sinf(t*2);
  const int hull[]={-28,6,29,6,18,13,-20,13,-28,6};
  const int sail[]={-3,3,-3,-19,-21,3,-3,3};
  const int jib[]={0,-16,20,3,0,3,0,-16};
  TRACE(x,y,0,hull);TRACE(x,y,0,sail);TRACE(x,y,0,jib);
  ln(x-3,y-20,x-3,y+6,0);ln(x-3,y-20,x-12,y-20+sinf(5*t)*2,10);
  for(int k=0;k<3;k++) for(int i=-64;i<64;i++)
    if(k==0 || (i+64+int(18*t))%17<10) point3(i,13+k*4+1.7f*sinf(.22f*i+3*t+k),k==1?0:10);
}
void haunted(float t){
  oval(-33,-10,11,11,-10);oval(-33,-10,9,9,-10);
  for(int i=-64;i<64;i++) point3(i,15+.0018f*i*i+2*sinf(i*.18f),-10);
  for(int i=-1;i<=1;i++){
    float x=i*16,h=i==0?-10:-2;
    box2(x-6,h,12,16-h,0);ln(x-8,h,x,h-11,0);ln(x,h-11,x+8,h,0);
    for(int k=-1;k<=1;k+=2) if(sinf(t*3+i+k)>-.8f) ln(x+k*3,h+3,x+k*3,h+6,10);
  }
  box2(-3,8,6,8,10);
  for(int i=0;i<5;i++){
    float x=fmodf(t*22+i*29,145.f)-72,y=-9+6*sinf(t*2+i),v=4*sinf(t*8+i);
    ln(x,y,x-5,y+v,10);ln(x,y,x+5,y+v,10);ln(x,y,x,y+2,10);
  }
}
void festival(float t){
  for(int i=0;i<30;i++) point3(i*73%128-64,i*19%44-22,-10);
  for(int i=0;i<5;i++){
    float u=fmodf(t*.42f+i*.2f,1.f),x=i*24-48,y=-7+5*cosf(i*4);
    float z=(i%3-1)*10;
    if(u<.25f){float h=23-(23-y)*u*4;ln(x,h,x,h+5,z);}
    else for(int j=0;j<18;j++){
      float a=j*TWO_PI/18+i,r=21*(1-expf(-5*(u-.25f))),fall=38*(u-.25f)*(u-.25f);
      float dx=cosf(a)*r,dy=sinf(a)*r*.7f;
      ln(x+dx,y+dy+fall,x+dx*.84f,y+dy*.84f+fall,z);
    }
  }
  for(int i=0;i<15;i++) ln(i*9-63,23,i*9-63,21-i%4,10);
}
void renderScene(int id,float t){
  memset(frame,0,sizeof frame);
  switch(id){
    case 1:roadster(t);break;
    case 2:reef(t);break;
    case 3:expressTrain(t);break;
    case 4:storm(t);break;
    case 5:butterfly(t);break;
    case 6:runner(t);break;
    case 7:regatta(t);break;
    case 8:haunted(t);break;
    case 9:festival(t);break;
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

