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

// Each sample selects a panel in camera space.
void ray3(float x,float y,float z,float X,float Y,float Z){
  int n=1+int(fmaxf(fabsf(X-x),fabsf(Y-y))*1.3f);
  for(int i=0;i<=n;i++){
    float q=float(i)/n;
    point3(x+q*(X-x),y+q*(Y-y),z+q*(Z-z));
  }
}
void line2(float x,float y,float X,float Y,float z){
  ray3(x,y,z,X,Y,z);
}
void halo(float x,float y,float r,float h,float z){
  int n=8+int(7*fmaxf(r,h));
  for(int i=0;i<n;i++){
    float a=TWO_PI*i/n;
    point3(x+r*cosf(a),y+h*sinf(a),z);
  }
}
void rush(float t){
  float car=6*sinf(1.15f*t)+2*sinf(2.2f*t),van=5*sinf(.8f*t);
  // Venetian blind sunset
  for(int i=-10;i<=10;i++){
    float w=sqrtf(100-i*i);
    if(i<0||i==1||i==2||i==5||i==8) line2(van-w,i-11,van+w,i-11,-14);
  }
  for(int i=-64;i<64;i++){
    float u=fabsf(i-van);
    if(u>11){
      float m=fabsf(fmodf(u+3*t+7,24.f)-12);
      point3(i,-2-(m*.76f+2*sinf(i*.4f+t))*fminf(1,(u-11)/16),-11);
    }
    point3(i,-1,-9);
  }
  for(int k=0;k<18;k++){
    float x=k*47%126-63,y=-22+k*29%11;
    if(fabsf(x-van)>13) point3(x,y,-12);
  }
  // Ground recedes as 1/distance. Skip grid where the coupe occludes it.
  for(int v=3;v<=24;v++){
    float f=v/24.f,c=van+(car-van)*f*f,z=v-10;
    for(int j=-6;j<=6;j++){
      float x=c+j*1.32f*v;
      if(j!=0 && (v<6||v>21||fabsf(x-car)>19))
        line2(x,v-2,x+j*1.32f,v-1,z);
    }
  }
  for(int k=0;k<10;k++){
    float v=25/(1+k-fmodf(t*2.4f,1.f));
    if(v>24||v<5) continue;
    for(int x=-64;x<64;x++) if(v<6||v>21||fabsf(x-car)>19) point3(x,v-1,v-10);
  }
  // Palms grow and cross the depth bands on approach.
  for(int j=0;j<3;j++){
    float q=fmodf(.46f*t+j/3.f,1.f),r=1+q*q*17;
    for(int s=-1;s<=1;s+=2){
      float a=van+s*(12+3.25f*r),b=-3-r*.75f,z=q*30-16;
      line2(a,r*.7f,a-s*r*.19f,b,z);
      for(int k=-2;k<=2;k++){
        float u=a-s*r*.19f;
        line2(u,b,u+k*r*.23f,b-r*.33f,z);
        line2(u+k*r*.23f,b-r*.33f,u+k*r*.39f,b+r*.11f*(abs(k)-1),z);
      }
    }
  }
  for(int s=-1;s<=1;s+=2){
    float x=car;
    ray3(x+8*s,5,1,x+14*s,10,9);
    line2(x+14*s,10,x+18*s,11,10);line2(x+18*s,11,x+16*s,18,11);
    line2(x+16*s,18,x+12*s,20,12);line2(x+12*s,20,x+10*s,18,12);
    for(int k=0;k<3;k++) line2(x+s*(6+k*3),13,x+s*(7+k*3),14,12);
    line2(x+14*s,20,x+17*s,23,16);
  }
  for(int i=0;i<3;i++) line2(car-8-i*2,5+2*i,car+8+i*2,5+2*i,1+i*3);
  line2(car-17,11,car+17,11,10);line2(car-16,18,car+16,18,12);
  line2(car-2,15,car+2,15,12);
}
void abyss(float t){
  for(int j=0;j<3;j++){
    float size=j==0?1:.4f,cx=j==0?7*sinf(.8f*t):(j==1?-43:43)+3*sinf(t+j);
    float u=t*2.5f+j,h=j==0?-4+3*sinf(u):5+10*sinf(t*.7f+j*3);
    float radius=size*(17+3*sinf(u)),base=j==0?0:-14;
    for(int k=0;k<80;k++){
      float a=k*TWO_PI/80;
      point3(cx+radius*cosf(a),h+size*(3*sinf(a)+1.4f*cosf(8*a)),base+radius*sinf(a));
      if(k%8==0) for(int i=0;i<26;i++){
        float b=PI*i/50;
        point3(cx+radius*cosf(a)*cosf(b),h+size*(3*sinf(a)*cosf(b)-13*sinf(b)),base+radius*sinf(a)*cosf(b));
      }
    }
    for(int k=0;k<7;k++) for(int i=0;i<23;i++){
      float w=k-3;
      point3(cx+radius*w*.23f+size*(1+i*.1f)*sinf(.43f*i-u+k),h+size*(i+1+2*cosf(k)),base+size*(9*sinf(k*4+i*.12f)));
    }
  }
  for(int i=0;i<16;i++) halo(i*47%120-60,26-fmodf(t*7+i*17,54.f),i%2,1,i%3*10-10);
}
void slip(float t){
  for(int i=0;i<8;i++){
    float q=fmodf(i/8.f+t*.32f,1.f),z=q*26-13,r=3+q*q*q*76;
    float x=17*sinf(2*t+q*3)*(1-q),y=7*cosf(t*1.4f+q*4)*(1-q);
    for(int j=0;j<6;j++){
      float a=j*PI/3+t*.7f+q*1.4f,b=a+PI/3;
      line2(x+r*cosf(a),y+r*sinf(a),x+r*cosf(b),y+r*sinf(b),z);
      if(j%2==0) ray3(x+r*cosf(a),y+r*sinf(a),z,x+r*1.4f*cosf(a+.08f),y+r*1.4f*sinf(a+.08f),z+3);
    }
  }
  for(int j=0;j<32;j++){
    float a=j*2.4f,r=12+fmodf(j*37+t*46,55.f);
    line2(r*cosf(a),.5f*r*sinf(a),(r+5)*cosf(a),.5f*(r+5)*sinf(a),10);
  }
}
void shrine(float t){
  float pan=6*sinf(t*.57f);
  halo(24+pan,-12,9,9,-16);
  for(int i=-64;i<64;i++){
    float h=5-17*expf(-.004f*(i+24-pan)*(i+24-pan))+1.7f*cosf(i*.21f);
    point3(i,h,-11);
    if(h<-6)point3(i,h+3+sinf(i*.8f),-11);
  }
  for(int j=0;j<3;j++){
    float d=1/(1+1.45f*(j+.6f+.46f*cosf(.7f*t))),x=pan*(1-d),r=d*37,z=d*38-15;
    for(int s=-1;s<=1;s+=2){
      line2(x+s*r*.62f,1+r*.6f,x+s*r*.54f,1-r*.7f,z);
      line2(x+s*r*.61f,1+r*.6f,x+s*r*.49f,1-r*.7f,z);
      line2(x,1-r*.7f,x+s*r,1-r*.78f,z);line2(x+s*r,1-r*.78f,x+s*r*1.12f,1-r*.88f,z);
    }
    line2(x-.76f*r,1-r*.45f,x+.76f*r,1-r*.45f,z);
  }
  for(int j=0;j<40;j++){
    float x=j*37%126-63,y=5+fmodf(2*t+j*13,19.f);
    if(fabsf(x)>12||y>13) line2(x,y,x+3+2*sinf(j+t*3),y,y-10);
  }
  for(int j=0;j<19;j++){
    float a=fmodf(j*43+9*t,142.f)-71,b=fmodf(j*17+6*t,52.f)-26;
    line2(a,b,a+1,b+sinf(t*4+j),11);
  }
}
void oracle(float t){
  float open=fminf(1,abs(fmodf(t,4.7f)-3.8f)*4),x=12*tanhf(3*sinf(1.6f*t)),y=2*cosf(2*t);
  for(int i=-45;i<=45;i++){
    float h=(1-i*i/2025.f)*17*open;
    for(int s=-1;s<=1;s+=2){
      point3(i,h*s,9);point3(i,h*s+s,9);
      if(i%5==0) line2(i,s*h,i+i*.08f,s*(h+4),-10);
    }
    for(int j=-16;j<=16;j++){
      float r=sqrtf((i-x)*(i-x)+(j-y)*(j-y)),a=atan2f(j-y,i-x);
      if(abs(j)<h && (abs(r-14)<.6f||abs(r-6)<.6f||(r>7&&r<13&&cosf(a*23+2*t+r*.42f)>.73f)))
        point3(i,j,0);
    }
  }
  if(open>.7f) halo(x+4,y-4,2,2,13);
  for(int s=-1;s<=1;s+=2) for(int j=0;j<3;j++){
    float u=s*(49+j*5+2*sinf(t*3));
    line2(u,0,u+s*3,-5,-9);line2(u,0,u+s*3,5,j==1?0:-9);
  }
}
void wyrm(float t){
  for(int i=0;i<110;i++){
    float q=i/110.f,a=i*.102f-t*2.6f,x=40-i*.89f+3*sinf(t),y=9*sinf(a),z=13*cosf(a);
    float r=6*(1-q)+1;
    point3(x,y-r,z);point3(x,y+r,z);point3(x,y+.4f*r,z+r);
    if(i%5==0){
      ray3(x,y-r,z,x-4,y-r-4,z+2);
      ray3(x,y+r,z,x-3,y,z+4);
    }
    if(i==0){
      halo(x,y,8,7,z);line2(x+4,y-3,x+15,y,z);line2(x+15,y,x+14,y+4,z);
      line2(x+14,y+4,x+5,y+5,z);line2(x+1,y-3,x+4,y-2,z+6);
      for(int s=-1;s<=1;s+=2){
        ray3(x,y-5,z+s*4,x-12,y-12,z+s*9);
        for(int j=0;j<26;j++) point3(x+13-j,y+3+s*(6+3*sinf(j*.28f+t*4)),z+s*10);
      }
    }
  }
  for(int i=0;i<32;i++) point3(64-fmodf(20*t+47*i,128.f),i*13%47-23,i%2?12:-12);
}
void galaxy(float t){
  float pitch=.35f+.14f*sinf(.55f*t);
  for(int i=0;i<440;i++){
    float q=(i+.5f)/440,r=3+54*q;
    float a=i%3*TWO_PI/3+q*6.6f-t*(.55f+.4f*(1-q))+.23f*sinf(i*71);
    float x=r*cosf(a),z=r*sinf(a),y=z*pitch+1.6f*cosf(i*29+t);
    point3(x,.16f*x+.73f*y,z);
  }
  for(int j=0;j<5;j++) halo(0,0,2+j,1+j*.57f,0);
  for(int k=0;k<16;k++){
    float a=k*43%121-60,b=k*19%43-21;
    point3(a,b,-17);
    if(cosf(3*t+k)>.94f){line2(a-1,b,a+1,b,12);line2(a,b-2,a,b+2,12);}
  }
}
void lotus(float t){
  float bloom=.5f+.5f*sinf(t*1.3f);
  for(int j=0;j<3;j++) for(int k=0;k<7;k++){
    float a=k*TWO_PI/7+t*.47f+j*.44f;
    for(int s=-1;s<=1;s+=2) for(int i=0;i<=39;i++){
      float q=i/39.f,w=s*6*sinf(PI*q),r=q*(9+9*j+bloom*(6+6*j));
      float x=r*cosf(a)-w*sinf(a),z=r*sinf(a)+w*cosf(a);
      float y=13-q*(32-5*j-10*bloom)+6*sinf(PI*q)+.25f*z;
      point3(x,y,z);
    }
  }
  for(int k=0;k<20;k++){
    float q=fmodf(.16f*t+k*.638f,1.f);
    point3((k%2?1:-1)*(25+k*17%33+4*cosf(k+t)),21-45*q,12*sinf(k+t));
  }
}
void renderScene(int id,float t){
  memset(frame,0,sizeof frame);
  switch(id){
    case 1:rush(t);break;
    case 2:saturn(t);break;
    case 3:abyss(t);break;
    case 4:slip(t);break;
    case 5:shrine(t);break;
    case 6:oracle(t);break;
    case 7:wyrm(t);break;
    case 8:galaxy(t);break;
    case 9:lotus(t);break;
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
  for(int i=0;i<2;i++) if(active[i]) bus[i]->setClock(400000);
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
    if(slideshow && elapsed>=16){mode=mode%9+1;elapsed=playTime=0;}
  }
  if(blank) memset(frame,0,sizeof frame);
  else renderScene(mode,playTime);
  for(layer=0;layer<3;layer++) if(active[layer] && !updatePlane(firstFrame)){
    if(bus[layer]){bus[layer]->setClock(100000); if(updatePlane(true)) continue;}
    active[layer]=false;
    Serial.printf("OLED %d transfer failed. Reset to retry.\n",layer+1);
  }
  firstFrame=false;
}






