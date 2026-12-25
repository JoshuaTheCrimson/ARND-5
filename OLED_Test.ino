#include <Wire.h>
uint8_t addr;
bool sendBytes(uint8_t mode, const uint8_t *p, size_t n) {
  Wire.beginTransmission(addr);
  Wire.write(mode);
  Wire.write(p,n);
  return Wire.endTransmission()==0;
}
bool pattern() {
  const uint8_t init[]={0xAE,0xD5,0x80,0xA8,63,0xD3,0,0x40,0xA1,0xC8,0xDA,0x12,0x81,0x45,0xA4,0xA6,0x20,2};
  if(!sendBytes(0,init,sizeof init)) return false;
  for(int page=0;page<8;page++){
    uint8_t pos[]={uint8_t(0xB0+page),0,0x10};
    if(!sendBytes(0,pos,3)) return false;
    for(int x=0;x<128;x+=16){
      uint8_t data[16]={};
      for(int i=0;i<16;i++){
        int col=x+i;
        if(page>=1 && page<=6 && col>=8 && col<=119){
          data[i]=(col==8||col==119||col==63||col==64)?255:page==1?1:page==6?128:0;
          if(page==3) data[i]|=128;
          if(page==4) data[i]|=1;
        }
      }
      if(!sendBytes(0x40,data,16)) return false;
    }
  }
  uint8_t on=0xAF;
  return sendBytes(0,&on,1);
}
void setup(){
  Serial.begin(115200);
  delay(1800);
  if(!Wire.begin(1,2,100000)){Serial.println("I2C start failed");return;}
  for(addr=0x3C;addr<=0x3D;addr++){
    Wire.beginTransmission(addr);
    if(Wire.endTransmission()==0){
      Serial.printf("OLED address responded at 0x%02X\n",addr);
      Serial.println(pattern()?"Pattern sent. Look for a rectangle with a cross.":"Transfer failed");
      return;
    }
  }
  Serial.println("No response at 0x3C or 0x3D. Check power, SDA, SCL and pull-ups.");
}
void loop(){delay(1000);}
