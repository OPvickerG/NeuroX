// harness7: the person reacts live to the firmware (AGENT=1). harness6: harness5 + per-event variation, short bites, electrode wander (see README). Runs the real sender firmware on a synthetic person (everyone model).
// Extra person params: TRA TRF (head/eye tremor on V), TRE (tremor EMG), NYS NYF (vertical nystagmus),
//   J<raw EMG>:<d>@t tense jaw (temples) | MAINS (50 Hz on both), BT (blink time scale), SPE SPD (spasm EMG / DC), MA (head movement), YQE YHE (yawn)
// Extra events: X<d>@t spasm | M<d>@t head movement | Y<d>@t yawn | H<d>@t held bite | P<pin>:<d>@t button
// env: MODE=blink|clench  N=events  BA=blink amp  BR=blink return ratio  BE=blink EMG amp (raw)
//      BW=blink EMG burst width (s)  JIT=amplitude jitter fraction  CE=clench EMG amp on temples (raw)
//      CV=fraction of clench EMG also on forehead  SEED=rng seed  TS / BS = thrScale / biteScale at boot
#include "Arduino.h"
#include "WiFi.h"
#include "esp_now.h"
#include "Preferences.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include <algorithm>
#include <random>
#include <vector>
static uint64_t g_us = 0;
void (*g_air)(const uint8_t*,int,double) = nullptr; void (*g_tick)(double) = nullptr;      // pair.cpp: the car sketch runs along
static uint64_t g_t0us=0, TJ=0;   // TJUMP=n : during the first 10 s the clock runs through n x 71.6 min (as if the board had been on that long)
static void jumpClock(){ static int k=0; if(TJ && k<8 && g_us>(uint64_t)((1.0+k*1.2)*1e6)){ const uint64_t part=(TJ*(k+1))/8-(TJ*k)/8; g_t0us+=part<<32; ++k; } } uint32_t micros(){ g_us += 17; return (uint32_t)(g_us+g_t0us); }
uint32_t millis(){ jumpClock(); return (uint32_t)((g_us+g_t0us)/1000); }
void delay(uint32_t ms){ g_us += (uint64_t)ms*1000; }
HS Serial; WiFiC WiFi;
struct Key{ double t; char c; bool sent; }; static std::vector<Key> keys;
int HS::available(){ for(auto&k:keys) if(!k.sent && g_us/1e6>=k.t) return 1; return 0; }
int HS::read(){ for(auto&k:keys) if(!k.sent && g_us/1e6>=k.t){ k.sent=true; return k.c; } return -1; }
static double txRoom=1e9, txT=0; static double txRate=0;   // TXRATE = bytes per second the serial port really takes (0 = endless)
int HS::availableForWrite(){ if(txRate<=0) return 256; const double t=g_us/1e6; txRoom=std::min(256.0,(txT==0?256.0:txRoom)+(t-txT)*txRate); txT=t; return (int)txRoom; }
static bool lineStart=true; static void agentLine(const std::string& l,double t); static bool AGENT=false; static std::string lineBuf;
size_t HS::write(const uint8_t* d,size_t n){
  if(txRate>0) txRoom-=n;
  if(AGENT){ static int show=getenv("SHOW")?1:0; for(size_t i=0;i<n;i++){ if(d[i]=='\n'){ if(show) printf("%9.3f| %s\n",g_us/1e6,lineBuf.c_str()); agentLine(lineBuf,g_us/1e6); lineBuf.clear(); } else lineBuf+=(char)d[i]; } return n; }
  static int ts=getenv("TSLOG")?1:0;
  if(!ts){ fwrite(d,1,n,stdout); return n; }
  for(size_t i=0;i<n;i++){ if(lineStart){ printf("%9.3f| ",g_us/1e6); lineStart=false; } putchar(d[i]); if(d[i]=='\n') lineStart=true; }
  return n; }
void digitalWrite(uint8_t,uint8_t){}
struct Btn{ double t,d; int pin; }; static std::vector<Btn> btns;
int digitalRead(uint8_t pin){ double t=g_us/1e6; for(auto&b:btns) if((int)pin==b.pin && t>=b.t && t<b.t+b.d) return 0; return 1; }
static bool g_buzz=false; static FILE* bzLog=nullptr;
double ledcSetup(uint8_t, double f, uint8_t){ return f; }
void ledcAttachPin(uint8_t, uint8_t){}
void ledcWrite(uint8_t, uint32_t duty){ bool on=duty>0; if(on!=g_buzz && bzLog) fprintf(bzLog,"%.3f %d\n",g_us/1e6,(int)on); g_buzz=on; }
static void agentPkt(char c,double t); static FILE* pktOut=nullptr; static char pktLast=0;
esp_err_t esp_now_send(const uint8_t*,const uint8_t* d,size_t n){
  if (pktOut && n>=4) fprintf(pktOut,"%llu %c %u\n",(unsigned long long)g_us,(char)d[2],(unsigned)d[3]);
  if(g_air) g_air(d,(int)n,g_us/1e6);
  agentPkt((char)d[2],g_us/1e6); (void)pktLast; return ESP_OK; }
static double env(const char* k,double d){ const char* v=getenv(k); return v?atof(v):d; }
static std::mt19937_64 gen((uint64_t)env("SEED",1));
static std::normal_distribution<double> G(0.0,1.0);
static double nV(){ return G(gen); } static double nH(){ return G(gen); }
struct Ev{ double t; int kind; double a, e; double fV[10], pV[10], fH[10], pH[10]; double dur=0, dc=1, br=1, dip=0, ts=1, rb=0; };
static double emgSig(const double* f,const double* p,double t){ double v=0; for(int k=0;k<10;k++) v+=sin(2*M_PI*f[k]*t+p[k]); return v/sqrt(5.0); }
static std::vector<Ev> evs;
static double BR, BW, CV, CDUR=1.0;
static double BT=1, TRA=0, TRF=5, TRE=0, NYS=0, NYF=3, MAINS=0, SPD=0, MA=120, YQE=60, YHE=80;
struct Fault{ double t,d; char k; }; static std::vector<Fault> faults; static int OFFM=0; static double CLIPW=0.03;   // OFFM 0 stuck high, 1 stuck low, 2 big mains hum, 3 floating + hum
static double gTf[10], gTp[10];
// harness6: values read once (getenv on every sample is slow)
static double pVN,pHN,pVDR,pHDR,pCDC,pSQDC,pSQLOBE,pCHV,pCTR,pCTT,pBZV,pBZH,pSQH,pBH, VOFF, HOFF, VLF, HLF, CPD, EVJ, CDJ, CDL, CDT, DWN;
struct LF { double y1=0,y2=0,h=0; };                       // slow electrode wander: 0.5-4 Hz noise
static double lfNext(LF& s, double sd){ if(sd<=0) return 0; static std::mt19937_64 g2((uint64_t)(getenv("SEED")?atof(getenv("SEED")):1)*31337ULL+9); static std::normal_distribution<double> N(0,1);
  const double a=0.0245*4; s.y1+=a/4*(N(g2)*6.4-s.y1); s.y2+=a/4*(s.y1-s.y2); s.h+=0.003*(s.y2-s.h); return sd*2.15*(s.y2-s.h); }
static LF lfV, lfH;
// what changes at second DRT (after the calibration): DRE eye size, DRJ bite size, DRN noise, DRM mains hum, DRW slow wander, DRO level jump
static double DRT=1e9, DRE=1, DRJ=1, DRN=1, DRM=0, DRW=0;
static double dr(double t){ return t<DRT? 0 : t>DRT+2? 1 : (t-DRT)/2; }
static double HUMF=50, HUM2=0, HUM3=0;                      // mains frequency, 2nd and 3rd overtone (part of MAINS)
static double hum(double t,double ph){ if(MAINS==0) return 0; const double w=2*M_PI*HUMF*t+ph; return MAINS*(sin(w) + (HUM2>0? HUM2*sin(2*w+1) : 0) + (HUM3>0? HUM3*sin(3*w+2) : 0)); }
static double vert(double t){
  const double dq=dr(t), dn=1+(DRN-1)*dq; double v = VOFF + dn*pVN*nV() + dq*(DRM*sin(2*M_PI*50*t+0.3) + DRW*(sin(2*M_PI*0.31*t)+0.6*sin(2*M_PI*0.83*t+1))) + 6*sin(2*M_PI*50*t) + lfNext(lfV,VLF) + pVDR*(sin(2*M_PI*0.17*t+0.7)+0.7*sin(2*M_PI*0.53*t+2.2)+0.5*sin(2*M_PI*1.1*t+0.1));
  for (auto&e:evs){ double x=t-e.t;
    if (e.kind==0 && x>-0.05 && x<0.6*BT*e.ts){ const double xs=x/(BT*e.ts);
      v += e.a*exp(-pow((xs-0.08)/0.045,2)) - BR*e.br*e.a*exp(-pow((xs-0.22)/0.07,2));
      v += e.e*exp(-pow((xs-0.06)/BW,2))*emgSig(e.fV,e.pV,t); // eyelid-muscle burst (40-150 Hz)
    }
    if (e.kind==12 && x>0 && x<e.a){ double en=(x<0.05? x/0.05 : x>e.a-0.1? (e.a-x)/0.1 : 1.0);
      v += en*(CV*e.e*emgSig(e.fV,e.pV,t) + pCDC*e.dc*e.e*std::min(1.0,0.7+0.3*exp(-(x)/1.5))); }
    if (e.kind==13 && x>0 && x<e.a){ double en=(x<0.04? x/0.04 : x>e.a-0.08? std::max(0.0,(e.a-x)/0.08) : 1.0);
      v += en*(0.6*e.e*emgSig(e.fV,e.pV,t) + SPD*(e.e/250.0)); }
    if (e.kind==10 && x>0 && x<e.a) v += 0.5*MA*sin(2*M_PI*1.1*x)*(x<0.3? x/0.3:1.0) + 30*sin(2*M_PI*0.4*x);
    if (e.kind==14 && x>0 && x<e.a){ double en=(x<0.6? x/0.6 : x>e.a-0.5? std::max(0.0,(e.a-x)/0.5) : 1.0);
      v += en*(YQE*emgSig(e.fV,e.pV,t) + 60.0); }
    if (e.kind==3 && x>0 && x<e.a+0.15){ double en=(x<0.12? x/0.12 : x>e.a? (e.a+0.15-x)/0.15 : 1.0);
      v += en*(e.e*emgSig(e.fV,e.pV,t) + pSQDC*(1.0-exp(-x/0.15))) + pSQLOBE*exp(-pow((x-0.08)/0.045,2)); }
    if (e.kind==4 && x>0 && x<e.a){ double ph=fmod(x,0.65); if(ph<0.30) v += pCHV*e.e*emgSig(e.fV,e.pV,t); }
    if (e.kind==5 && x>0 && x<e.a){ double ph=fmod(x*7.3+sin(x*3.1),1.0); if(ph<0.55) v += 0.5*e.e*emgSig(e.fV,e.pV,t); }
    if (e.kind==7 && x>0 && x<e.a){ double en=(x<0.1? x/0.1 : x>e.a-0.1? (e.a-x)/0.1 : 1.0); v += en*e.e*emgSig(e.fV,e.pV,t); }
    if (e.kind==6 && x>0 && x<e.a){ double w=fmod(x,1.2); if(w<0.85 && fmod(x*4.5,1.0)<0.5) v += 0.3*e.e*emgSig(e.fV,e.pV,t); }
    if (e.kind==2 && x>0 && x<1.6){ double up=1.0/(1.0+exp(-(x-0.015)/0.006)), dn=1.0/(1.0+exp(-(x-1.215)/0.006)); v += e.a*(up-dn); }
    if (e.kind==1 && e.dip!=0 && x>-0.10 && x<0.30) v -= e.dip*exp(-pow((x-CDT)/0.04,2));     // jaw starts to move: short dip before the rise
    if (e.kind==1 && e.rb!=0 && x>e.dur-0.05 && x<e.dur+0.35) v += e.rb*exp(-pow((x-e.dur-0.10)/0.06,2));   // jaw opens again
    if (e.kind==1 && x>0 && x<e.dur){
      const double CDUR=e.dur, rl=std::min(0.1,0.4*CDUR); double en=(x<0.05? x/0.05 : x>CDUR-rl? (CDUR-x)/rl : 1.0);
      const double xd=x-CDL, ed= CDL<=0? en : (xd<=0? 0 : xd<0.06? xd/0.06 : x>CDUR? 0 : x>CDUR-rl? (CDUR-x)/rl : 1.0);
      v += en*CV*e.e*emgSig(e.fV,e.pV,t) + ed*pCDC*e.dc*e.e + pCTR*e.e*(x/0.03<1? x/0.03:1.0)*exp(-x/pCTT);  // EMG + DC shift + bite movement transient
    }
  }
  if (g_buzz) v += pBZV;
  v += TRA*sin(2*M_PI*TRF*t) + NYS*sin(2*M_PI*NYF*t+1.0) + hum(t,0);
  if (TRE>0) v += TRE*std::max(0.0,sin(2*M_PI*TRF*t))*emgSig(gTf,gTp,t);
  return v<0?0:v>4095?4095:v;
}
static double faulty(double v,double t,char pad,char gl){
  for(auto&f:faults) if(f.k==(pad=='o'?'N':'n') && t>=f.t && t<f.t+1.5){ const double x=t-f.t, a=fabs(f.d); v+= f.d>0? a*exp(-x/0.15) : a*exp(-x/0.2)*sin(2*M_PI*6*x); }   // cable jerk: jump that fades, or a swing
  for(auto&f:faults) if(t>=f.t && t<f.t+f.d){
    if(f.k==pad){ if(OFFM==0) v=4095; else if(OFFM==1) v=0; else if(OFFM==2) v=2048+3500*sin(2*M_PI*50*t); else v=1700+500*sin(2*M_PI*50*t)+120*emgSig(gTf,gTp,t)+300*sin(2*M_PI*0.7*t); }
    if(f.k==gl) v+=450*emgSig(gTf,gTp,t); if(f.k==(pad=='o'?'u':'U') && fmod(t-f.t,0.10)<CLIPW) v=4095; }
  return v<0?0:v>4095?4095:v; }
static double horiz(double t){
  const double dq=dr(t), dn=1+(DRN-1)*dq; double v = HOFF + dn*pHN*nH() + dq*(DRM*sin(2*M_PI*50*t+0.9) + DRW*sin(2*M_PI*0.27*t+2)) + lfNext(lfH,HLF) + pHDR*(sin(2*M_PI*0.11*t+1.3)+0.6*sin(2*M_PI*0.37*t+0.4)+0.4*sin(2*M_PI*0.83*t+2.1));
  for (auto&e:evs){ double x=t-e.t;
    if (e.kind==1 && x>0 && x<e.dur){ const double CDUR=e.dur, rl=std::min(0.1,0.4*CDUR); double en=(x<0.05? x/0.05 : x>CDUR-rl? (CDUR-x)/rl : 1.0); v += en*e.e*emgSig(e.fH,e.pH,t); } // temporalis
    if (e.kind==8 && x>0 && x<1.6){ double up=1.0/(1.0+exp(-(x-0.03)/0.012)), dn=1.0/(1.0+exp(-(x-1.23)/0.012)); v += e.a*(up-dn); }
    if (e.kind==3 && x>0 && x<e.a) v += pSQH*e.e*emgSig(e.fH,e.pH,t);
    if (e.kind==4 && x>0 && x<e.a){ double ph=fmod(x,0.65); if(ph<0.30) v += e.e*emgSig(e.fH,e.pH,t); }
    if (e.kind==5 && x>0 && x<e.a){ double ph=fmod(x*7.3+sin(x*3.1),1.0); if(ph<0.55) v += 0.4*e.e*emgSig(e.fH,e.pH,t); }
    if (e.kind==6 && x>0 && x<e.a){ double w=fmod(x,1.2); if(w<0.85 && fmod(x*4.5,1.0)<0.5) v += 0.5*e.e*emgSig(e.fH,e.pH,t); }
    if (e.kind==0 && x>-0.05 && x<0.6*BT) v += pBH*e.e*exp(-pow((x/BT-0.06)/BW,2))*emgSig(e.fH,e.pH,t);               // a little blink EMG at temples
    if (e.kind==12 && x>0 && x<e.a){ double en=(x<0.05? x/0.05 : x>e.a-0.1? (e.a-x)/0.1 : 1.0); v += en*e.e*emgSig(e.fH,e.pH,t); }
    if (e.kind==13 && x>0 && x<e.a){ double en=(x<0.04? x/0.04 : x>e.a-0.08? std::max(0.0,(e.a-x)/0.08) : 1.0); v += en*e.e*emgSig(e.fH,e.pH,t); }
    if (e.kind==10 && x>0 && x<e.a) v += 0.3*MA*sin(2*M_PI*1.1*x+0.5) + 0.25*MA*0.3*emgSig(e.fH,e.pH,t);
    if (e.kind==14 && x>0 && x<e.a){ double en=(x<0.6? x/0.6 : x>e.a-0.5? std::max(0.0,(e.a-x)/0.5) : 1.0); v += en*YHE*emgSig(e.fH,e.pH,t); }
    if (e.kind==15 && x>0 && x<e.a){ double en=(x<0.3? x/0.3 : x>e.a-0.3? std::max(0.0,(e.a-x)/0.3) : 1.0); v += en*e.e*emgSig(e.fH,e.pH,t); }   // teeth lightly pressed together
  }
  if (g_buzz) v += pBZH;
  v += hum(t,0.4) + 0.3*TRA*sin(2*M_PI*TRF*t+0.3);
  if (TRE>0) v += 1.3*TRE*std::max(0.0,sin(2*M_PI*TRF*t))*emgSig(gTf,gTp,t);
  return v<0?0:v>4095?4095:v;
}
static std::vector<std::pair<int,int>> rep; static bool repOn=false;   // REPLAY=file: a real recording (key x), lines R<V*4>,<H*4>
int analogRead(uint8_t pin){ double t=g_us/1e6; if(repOn){ static size_t i=0; static int k=0; if(rep.empty()) return 2048; const auto& s=rep[std::min(i,rep.size()-1)]; const int v=pin==1?s.first:s.second, o=v/4+((k%4)<(v%4)?1:0); if(++k==8){ k=0; ++i; } return o; } double v=faults.empty()? (pin==1? vert(t) : horiz(t)) : pin==1? faulty(vert(t),t,'o','g') : faulty(horiz(t),t,'O','G');
  static const bool FV=getenv("FLIPV"), FH=getenv("FLIPH"); if(pin==1? FV : FH){ v=2*(pin==1? VOFF : HOFF)-v; v= v<0?0: v>4095?4095:v; }      // FLIPV / FLIPH: the two electrodes of a pill the wrong way round
  return (int)lround(v); }
void setup(); void loop();
static double tEnd=0;
static void addEvent(const std::string& it){          // one schedule item, e.g. "B@12.3"
  size_t at=it.find('@'); double t=atof(it.substr(at+1).c_str()); static double BA=env("BA",300), BE=env("BE",150), JIT=env("JIT",0.15), CE=env("CE",200); static std::uniform_real_distribution<double> J(1.0-JIT,1.0+JIT);
      std::mt19937_64 gen((uint64_t)env("SEED",1)*1000003ULL + (uint64_t)llround(t*1000.0)*7919ULL + (uint64_t)it[0]);  // per-event: adding later events never changes earlier ones
      if (it[0]=='b') evs.push_back(Ev{t,0,env("WEAK",0.65)*BA*J(gen),env("WEAK",0.65)*BE*J(gen),{},{},{},{}});
      else if (it[0]=='B') { Ev e{t,0,BA*J(gen),BE*J(gen),{},{},{},{}}; double w=at>1? atof(it.substr(1,at-1).c_str()):0; if(w>0) e.ts=w; evs.push_back(e); }
      else if (it[0]=='C') { double d=at>1? atof(it.substr(1,at-1).c_str()):0; evs.push_back(Ev{t,1,d,CE*J(gen),{},{},{},{}}); }
      else if (it[0]=='E') { double a=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,2,a,0,{},{},{},{}}); }
      else if (it[0]=='q') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,7,d,env("FQE",70)*J(gen),{},{},{},{}}); }
      else if (it[0]=='Q') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,3,d,env("SQE",300)*J(gen),{},{},{},{}}); }
      else if (it[0]=='W') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,4,d,env("CHE",250),{},{},{},{}}); }
      else if (it[0]=='T') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,5,d,env("TKE",250),{},{},{},{}}); }
      else if (it[0]=='S') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,6,d,env("TKE",250),{},{},{},{}}); }
      else if (it[0]=='h') { double a=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,8,a,0,{},{},{},{}}); }
      else if (it[0]=='H') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,12,d,env("CE",200)*J(gen),{},{},{},{}}); }
      else if (it[0]=='X') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,13,d,env("SPE",300)*J(gen),{},{},{},{}}); }
      else if (it[0]=='M') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,10,d,0,{},{},{},{}}); }
      else if (it[0]=='Y') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,14,d,0,{},{},{},{}}); }
      else if (it[0]=='P') { size_t c=it.find(':'); int pin=atoi(it.substr(1,c-1).c_str()); double d=atof(it.substr(c+1,at-c-1).c_str()); btns.push_back({t,d,pin}); }
      else if (it[0]=='J') { size_t c=it.find(':'); double am=atof(it.substr(1,c-1).c_str()); evs.push_back(Ev{t,15,atof(it.substr(c+1,at-c-1).c_str()),am,{},{},{},{}}); }
      else if (it[0]=='K') keys.push_back({t,it[1],false});
      else if (it[0]=='O'||it[0]=='o'||it[0]=='G'||it[0]=='g'||it[0]=='u'||it[0]=='U'||it[0]=='n'||it[0]=='N') faults.push_back({t,atof(it.substr(1,at-1).c_str()),it[0]});
}
static void finishEvent(Ev& e){
  std::uniform_real_distribution<double> F(40.0,150.0), P(0.0,2*M_PI);
  std::mt19937_64 eg((uint64_t)env("SEED",1)*2654435761ULL + (uint64_t)llround(e.t*1000.0)*104729ULL + (uint64_t)e.kind);
  for(int k=0;k<10;k++){ e.fV[k]=F(eg); e.pV[k]=P(eg); e.fH[k]=F(eg); e.pH[k]=P(eg); }
      std::mt19937_64 eg2((uint64_t)env("SEED",1)*911382323ULL + (uint64_t)llround(e.t*1000.0)*972663749ULL + (uint64_t)e.kind); std::normal_distribution<double> N(0,1);
    if (e.kind==1){ e.dur=(e.a>0?e.a:CDUR); if(CDJ>0) e.dur*=exp(CDJ*N(eg2)); }
    if (EVJ>0){
      if (e.kind==0){ e.a*=exp(0.5*EVJ*N(eg2)); e.br=exp(EVJ*N(eg2)); e.ts*=exp(0.3*EVJ*N(eg2)); e.e*=exp(0.8*EVJ*N(eg2)); }
      if (e.kind==0 && DWN>0 && std::uniform_real_distribution<double>(0,1)(eg2)<DWN){ e.a*=0.25; e.br*=4.0*std::max(0.5,0.55/std::max(0.05,BR)); }
      if (e.kind==1){ e.dc=exp(1.0*EVJ*N(eg2)); if(N(eg2)>1.6) e.dc*=-0.6; e.e*=exp(0.4*EVJ*N(eg2)); e.rb=env("CRB",0)*e.e*N(eg2); }
    }
    if (e.kind==1 && CPD>0) e.dip=CPD*e.e*exp(0.5*N(eg2));
  
}

// ------------------------------------------------------------------ the person (AGENT=1)
struct Rng{ std::mt19937_64 g; double u(double a,double b){ return std::uniform_real_distribution<double>(a,b)(g);} double ex(double r){ return std::exponential_distribution<double>(r)(g);} };
static Rng A;
static double aReact,aReady,aP0,aP1,aP2,aP3,aSqz,aD0,aD1,aC0,aC1,aBlink,aSlow,aCalCD,aCDv; static int aStyle; static std::string aInv;
static void put(const char* f,...){ char b[64]; va_list v; va_start(v,f); vsnprintf(b,64,f,v); va_end(v); if(getenv("SHOW")) printf("%9.3f| ........ you: %s\n",g_us/1e6,b); size_t n0=evs.size(); addEvent(b); for(size_t i=n0;i<evs.size();i++) finishEvent(evs[i]); }
struct Plan{ double t; int k; int rd; double tb; }; static std::vector<Plan> plan; static std::vector<std::pair<double,char>> mv; static char mvLast='S';
static int aState=0, aRound=0, aCount=0, aTry=0, ROUNDS=3, PER=6; static double aNext=1e9, aUnl=0, aLockT=0, aLifeEnd=0; static bool aLocked=true, aBiteU=false, aReadySeen=false; static double aReadyT=0;
static int nUnlFail=0,nTries=0,nRelock=0,nLifeUnl=0,nLifeMv=0,nCalTry=0; static bool aGoodCal=false; static double aDone=0; static double LIFE=240;
static const char* KN[4]={"B","BB","C","CC"}; static const char KE[4]={'R','<','F','>'};
static void agentPkt(char c,double t){ if(!AGENT) return; if(c!=mvLast && c!='S'){ mv.push_back({t,c}); if(aState==5) nLifeMv++; } mvLast=c; }
static void agentLine(const std::string& l,double t){
  auto has=[&](const char* s){ return l.find(s)!=std::string::npos; };
  static const double SLOP=env("SLOP",0); const bool pb=has("[AUTO] BLINK"), pc=has("[AUTO] CLENCH");      // SLOP: how often you get a calibration prompt wrong
  if((pb||pc) && SLOP>0 && A.u(0,1)<SLOP){ const int w=(int)A.u(0,4.999); const double q=t+aReact;
    if(w==0){}                                                                                              // nothing
    else if(w==1){ if(pb){ put("B@%.3f",q); put("B@%.3f",q+.45); } else { put("C%.3f@%.3f",aCalCD,q); put("C%.3f@%.3f",aCalCD,q+aCalCD+.3); } }     // twice
    else if(w==2){ if(pb) put("C%.3f@%.3f",aCalCD,q); else put("B@%.3f",q); }                               // the other gesture
    else if(w==3){ if(pb) put("B@%.3f",q+A.u(.8,1.8)); else put("C%.3f@%.3f",aCalCD,q+A.u(.8,1.8)); }       // late
    else { if(pb) put("b@%.3f",q); else put("C%.3f@%.3f",aCalCD*.4,q); } }                                  // much too weak / short
  else if(pb) put("B@%.3f",t+aReact);
  else if(pc) put("C%.3f@%.3f",aCalCD,t+aReact);
  else if(has("[AUTO] CLOSE")) put("Q%.2f@%.3f",3.0+0.5*aReact,t+aReact);
  else if(has("[AUTO]") && has("CALIBRATION")) nCalTry++;
  else if(has("calibrated for you")) aGoodCal=true;
  else if(has("[AUTO] done")){ aBiteU=has("BITE AND HOLD"); if(aState==0){ aDone=t; aState=1; aNext=t+3; } }
  else if(has("[LOCK] LOCKED")){ aLocked=true; aLockT=t; }
  else if(has("READY - drive")){ aLocked=false; aReadySeen=true; aReadyT=t; }
  else if(has("UNLOCKED") && aState==5) nLifeUnl++;
}
static void bgBlinks(double a,double b){ double t=a; for(;;){ t+=A.ex(aBlink/60.0); if(t>=b) break; put("b@%.3f",t); }
  for(char k:aInv){ double rate=k=='B'?4.0:2.0; t=a; for(;;){ t+=A.ex(rate/60.0); if(t>=b) break; if(k=='X') put("X%.2f@%.3f",A.u(.2,1.0),t); if(k=='M') put("M%.1f@%.3f",A.u(.8,2.5),t); if(k=='B') put("B@%.3f",t); } } }
static double doGesture(int k,double t){                      // returns the time until the command must be out
  const double cd=CDUR*(aStyle?A.u(.9,1.15):1.0);
  if(k==0){ put("B@%.3f",t); return 1.05; }
  if(k==1){ double g,w=1; if(aStyle){ double u=A.u(0,1); g= u<.30+.5*aSlow? A.u(.35,.60) : u<.70+.2*aSlow? A.u(.18,.23) : A.u(.24,.34); g*=BT; w= g<.24?.72: g<.32?.85:1.0; put("B%.2f@%.3f",w,t); put("B%.2f@%.3f",w,t+g); }
    else { g=A.u(aD0,aD1)*BT; put("B@%.3f",t); put("B@%.3f",t+g); } return g+.3; }
  if(k==2){ put("C%.3f@%.3f",cd,t); return 1.6+std::max(0.0,cd-.7); }
  double g= aStyle? (A.u(0,1)<.35+.4*aSlow? A.u(.30,.55):A.u(.11,.24)) : A.u(aC0,aC1); put("C%.3f@%.3f",cd,t); put("C%.3f@%.3f",cd*(aStyle?A.u(.9,1.1):1.0),t+cd+g); return cd+g+.95+cd*.3; }
static void unlock(double t){ aTry++; nTries++; aUnl=t; aReadySeen=false; put(aBiteU?"H%.2f@%.3f":"Q%.2f@%.3f",aSqz,t); aState=2; aNext=t+9.0; }
static void lifeStep(double t){ static const char* K[]={"B","b","BB","E","h","T","S","W","q","C","C","Qs","Y","M"}; std::string k=K[(int)A.u(0,13.999)]; double d=.4; static const double E4[4]={-300,-150,150,300},H4[4]={-400,-200,200,400};
  if(k=="B"||k=="b"||k=="C") put("%s@%.3f",k.c_str(),t); if(k=="BB"){ put("B@%.3f",t); put("B@%.3f",t+.4); } if(k=="E"){ put("E%.0f@%.3f",E4[(int)A.u(0,3.999)],t); d=1.3; } if(k=="h"){ put("h%.0f@%.3f",H4[(int)A.u(0,3.999)],t); d=1.3; }
  if(k=="T"){ d=A.u(1,3); put("T%.1f@%.3f",d,t);} if(k=="S"){ d=A.u(2,6); put("S%.1f@%.3f",d,t);} if(k=="W"){ d=A.u(3,8); put("W%.1f@%.3f",d,t);} if(k=="q"){ d=A.u(.3,2.5); put("q%.1f@%.3f",d,t);} if(k=="Qs"){ d=A.u(.3,1.5); put("Q%.2f@%.3f",d,t);} if(k=="Y"){ d=A.u(3,6); put("Y%.1f@%.3f",d,t);} if(k=="M"){ d=A.u(1,3); put("M%.1f@%.3f",d,t);}
  const double nx=t+d+A.u(1.0,4.0); bgBlinks(t,nx); aNext=nx; }
static double aBg=6;
static bool agentStep(double t){                               // false = session over
  if(aState==0){ if(t>=aBg-0.5){ static bool first=true; if(!first) put("b@%.3f",aBg); first=false; aBg+=std::max(0.4,A.ex(aBlink/60.0)); } return t<200; }   // you also blink normally while you calibrate
  if(aState==2){                                               // waiting for READY
    if(aReadySeen){ aNext=aReadyT+aReady; aState=3; aTry=0; return true; }
    if(t>=aNext){ nUnlFail++; if(aTry<3) unlock(t); else { aTry=0; aState=3; aNext=t; } } return true; }
  if(t<aNext) return true;
  if(aState==1){ if(aRound>=ROUNDS){ if(!aLocked && LIFE>0){ aNext=t+0.5; return true; } aState=5; aLifeEnd=t+LIFE; if(LIFE<=0) return false; lifeStep(t); return true; } unlock(t); aCount=0; return true; }
  if(aState==3){
    if(aCount>=PER){ aRound++; aState=1; aNext=t+A.u(5.0,7.0); return true; }
    if(aLocked && aLockT<=t-aReact){ nRelock++; unlock(t); return true; }
    int k=(int)A.u(0,3.999); const double lat=doGesture(k,t), nx=t+lat+(A.u(0,1)<.5?A.u(aP0,aP2):A.u(aP0,aP3))+.42; plan.push_back({t,k,aRound,nx}); aCount++; bgBlinks(t+lat+.3,nx-.1); aNext=nx; return true; }
  if(aState==5){ if(t>=aLifeEnd) return false; lifeStep(t); return true; }
  return true; }
static void agentReport(){ int ok=0,wrongmv=0; printf("{\"n\":%d,\"g\":[",(int)plan.size());
  for(size_t i=0;i<plan.size();i++){ auto&p=plan[i]; double tb=(i+1<plan.size()&&plan[i+1].rd==p.rd)?plan[i+1].t:p.t+4.0; std::string g; for(auto&m:mv) if(m.first>=p.t && m.first<tb+.2) g+=m.second; bool o=g.size()&&g[0]==KE[p.k]; ok+=o; wrongmv+=(g.size()&&!o)+(g.size()>1?(int)g.size()-1:0);
    double lat=-1; for(auto&m:mv) if(m.first>=p.t && m.first<tb+.2){ lat=m.first-p.t; break; } printf("%s[%.2f,\"%s\",\"%s\",%.2f]",i?",":"",p.t,KN[p.k],g.c_str(),lat); }
  printf("],\"ok\":%d,\"wrongmove\":%d,\"unl_fail\":%d,\"tries\":%d,\"relock\":%d,\"life_unl\":%d,\"life_mv\":%d,\"cal\":%d,\"calgood\":%d,\"bite\":%d,\"done\":%.1f}\n",ok,wrongmv,nUnlFail,nTries,nRelock,nLifeUnl,nLifeMv,nCalTry,(int)aGoodCal,(int)aBiteU,aDone); }
int main(){
  const char* mode=getenv("MODE"); bool clench = mode && !strcmp(mode,"clench");
  int N=(int)env("N",30); double BA=env("BA",300), BE=env("BE",150), JIT=env("JIT",0.15), CE=env("CE",200);
  CDUR=env("CD",1.0); BR=env("BR",0.75); BW=env("BW",0.04); CV=env("CV",0.3);
  BT=env("BT",1); TRA=env("TRA",0); TRF=env("TRF",5); TRE=env("TRE",0); NYS=env("NYS",0); NYF=env("NYF",3);
  MAINS=env("MAINS",0); SPD=env("SPD",80); MA=env("MA",120); YQE=env("YQE",60); YHE=env("YHE",80);
  { std::mt19937_64 tg((uint64_t)env("SEED",1)*77ULL+5); std::uniform_real_distribution<double> F(40.0,150.0), P(0.0,2*M_PI); for(int k=0;k<10;k++){ gTf[k]=F(tg); gTp[k]=P(tg);} }
  pVN=env("VN",8); pHN=env("HN",8); pVDR=env("VDR",0); pHDR=env("HDR",0); pCDC=env("CDC",0.3); pSQDC=env("SQDC",250); pSQLOBE=env("SQLOBE",0); pCHV=env("CHV",0.6);
  pCTR=env("CTR",0); pCTT=env("CTT",0.06); pBZV=env("BZV",0); pBZH=env("BZH",0); pSQH=env("SQH",0.25); pBH=env("BH",0.15);
  VOFF=env("VOFF",2048); HOFF=env("HOFF",2048); VLF=env("VLF",0); HLF=env("HLF",0); CPD=env("CPD",0); EVJ=env("EVJ",0); CDJ=env("CDJ",0); CDL=env("CDL",0); CDT=env("CDT",0.06); DWN=env("DWN",0);
  std::uniform_real_distribution<double> J(1.0-JIT,1.0+JIT);
  tEnd=8.0+N*2.6+2.0; AGENT=getenv("AGENT")!=nullptr; OFFM=(int)env("OFFM",0); CLIPW=env("CLIPW",0.03); TJ=(uint64_t)env("TJUMP",0); txRate=env("TXRATE",0); g_t0us=(uint64_t)env("T0MS",0)*1000ULL;
  if (getenv("SCHED")) {                           // "B@t" blink, "C@t" clench, "K<c>@t" serial key
    std::string sc=getenv("SCHED"); size_t p=0; tEnd=0;
    while (p<sc.size()){ size_t q=sc.find(',',p); if(q==std::string::npos) q=sc.size(); std::string it=sc.substr(p,q-p); p=q+1;
      size_t at=it.find('@'); double t=atof(it.substr(at+1).c_str()); if(t+3>tEnd) tEnd=t+3;
      std::mt19937_64 gen((uint64_t)env("SEED",1)*1000003ULL + (uint64_t)llround(t*1000.0)*7919ULL + (uint64_t)it[0]);  // per-event: adding later events never changes earlier ones
      if (it[0]=='b') evs.push_back(Ev{t,0,env("WEAK",0.65)*BA*J(gen),env("WEAK",0.65)*BE*J(gen),{},{},{},{}});
      else if (it[0]=='B') { Ev e{t,0,BA*J(gen),BE*J(gen),{},{},{},{}}; double w=at>1? atof(it.substr(1,at-1).c_str()):0; if(w>0) e.ts=w; evs.push_back(e); }
      else if (it[0]=='C') { double d=at>1? atof(it.substr(1,at-1).c_str()):0; evs.push_back(Ev{t,1,d,CE*J(gen),{},{},{},{}}); }
      else if (it[0]=='E') { double a=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,2,a,0,{},{},{},{}}); }
      else if (it[0]=='q') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,7,d,env("FQE",70)*J(gen),{},{},{},{}}); }
      else if (it[0]=='Q') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,3,d,env("SQE",300)*J(gen),{},{},{},{}}); }
      else if (it[0]=='W') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,4,d,env("CHE",250),{},{},{},{}}); }
      else if (it[0]=='T') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,5,d,env("TKE",250),{},{},{},{}}); }
      else if (it[0]=='S') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,6,d,env("TKE",250),{},{},{},{}}); }
      else if (it[0]=='h') { double a=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,8,a,0,{},{},{},{}}); }
      else if (it[0]=='H') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,12,d,env("CE",200)*J(gen),{},{},{},{}}); }
      else if (it[0]=='X') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,13,d,env("SPE",300)*J(gen),{},{},{},{}}); }
      else if (it[0]=='M') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,10,d,0,{},{},{},{}}); }
      else if (it[0]=='Y') { double d=atof(it.substr(1,at-1).c_str()); evs.push_back(Ev{t,14,d,0,{},{},{},{}}); }
      else if (it[0]=='P') { size_t c=it.find(':'); int pin=atoi(it.substr(1,c-1).c_str()); double d=atof(it.substr(c+1,at-c-1).c_str()); btns.push_back({t,d,pin}); }
      else if (it[0]=='O'||it[0]=='o'||it[0]=='G'||it[0]=='g'||it[0]=='u'||it[0]=='U'||it[0]=='n'||it[0]=='N') faults.push_back({t,atof(it.substr(1,at-1).c_str()),it[0]});
      else if (it[0]=='J') { size_t c=it.find(':'); double am=atof(it.substr(1,c-1).c_str()); evs.push_back(Ev{t,15,atof(it.substr(c+1,at-c-1).c_str()),am,{},{},{},{}}); }
      else if (it[0]=='K') keys.push_back({t,it[1],false}); }
  } else {
    for (int i=0;i<N;i++){ double t=8.0+i*2.6; if (clench) evs.push_back(Ev{t,1,0,CE*J(gen),{},{},{},{}}); else evs.push_back(Ev{t,0,BA*J(gen),BE*J(gen),{},{},{},{}}); }
  }
  { std::uniform_real_distribution<double> F(40.0,150.0), P(0.0,2*M_PI);
    for (auto&e:evs){ std::mt19937_64 eg((uint64_t)env("SEED",1)*2654435761ULL + (uint64_t)llround(e.t*1000.0)*104729ULL + (uint64_t)e.kind);
      for(int k=0;k<10;k++){ e.fV[k]=F(eg); e.pV[k]=P(eg); e.fH[k]=F(eg); e.pH[k]=P(eg); } } }
  HUMF=env("HUMF",50); HUM2=env("HUM2",0); HUM3=env("HUM3",0);
  DRT=env("DRT",1e9); DRE=env("DRE",1); DRJ=env("DRJ",1); DRN=env("DRN",1); DRM=env("DRM",0); DRW=env("DRW",0);
  for (auto&e:evs){                                          // harness6: no two blinks / bites are the same
    if (e.t>DRT){ if(e.kind==0){ e.a*=DRE; e.e*=DRE; } if(e.kind==1) e.e*=DRJ; }
    std::mt19937_64 eg((uint64_t)env("SEED",1)*911382323ULL + (uint64_t)llround(e.t*1000.0)*972663749ULL + (uint64_t)e.kind); std::normal_distribution<double> N(0,1);
    if (e.kind==1){ e.dur=(e.a>0?e.a:CDUR); if(CDJ>0) e.dur*=exp(CDJ*N(eg)); }
    if (EVJ>0){
      if (e.kind==0){ e.a*=exp(0.5*EVJ*N(eg)); e.br=exp(EVJ*N(eg)); e.ts*=exp(0.3*EVJ*N(eg)); e.e*=exp(0.8*EVJ*N(eg)); }
      if (e.kind==0 && DWN>0 && std::uniform_real_distribution<double>(0,1)(eg)<DWN){ e.a*=0.25; e.br*=4.0*std::max(0.5,0.55/std::max(0.05,BR)); }
      if (e.kind==1){ e.dc=exp(1.0*EVJ*N(eg)); if(N(eg)>1.6) e.dc*=-0.6; e.e*=exp(0.4*EVJ*N(eg)); e.rb=env("CRB",0)*e.e*N(eg); }
    }
    if (e.kind==1 && CPD>0) e.dip=CPD*e.e*exp(0.5*N(eg));
  }
  if (getenv("PKT_OUT")) pktOut=fopen(getenv("PKT_OUT"),"w");
  if (getenv("BZ_OUT")) bzLog=fopen(getenv("BZ_OUT"),"w");
  if (getenv("NVS_IN")) { FILE* f=fopen(getenv("NVS_IN"),"rb"); uint32_t kl,vl; char kb[64];   // whole flash store
    while (f && fread(&kl,4,1,f)==1 && kl<64 && fread(kb,1,kl,f)==kl && fread(&vl,4,1,f)==1) {
      std::vector<uint8_t> v(vl); if (vl && fread(v.data(),1,vl,f)!=vl) break; Preferences::store()[std::string(kb,kl)]=v; }
    if (f) fclose(f); }
  if (getenv("PREF_IN")) { FILE* f=fopen(getenv("PREF_IN"),"rb"); if(f){ std::vector<uint8_t> b(4096); size_t n=fread(b.data(),1,b.size(),f); fclose(f); b.resize(n); Preferences::store()["train"]=b; } }
  if(AGENT){ evs.clear(); A.g.seed((uint64_t)env("SEED",1)*7777777ULL+3); aReact=env("A_react",.4); aReady=env("A_ready",.6); aP0=env("A_p0",.8); aP2=env("A_p1",1.8); aP3=aP2; aSqz=env("A_sqz",3.6); aD0=env("A_d0",.35); aD1=env("A_d1",.45); aC0=env("A_c0",.35); aC1=env("A_c1",.55);
    aBlink=env("A_blink",15); aSlow=env("A_slow",0); aCalCD=env("A_calcd",CDUR); aStyle=(int)env("A_style",0); LIFE=env("LIFE_S",240); ROUNDS=(int)env("ROUNDS",3); if(getenv("A_inv")) aInv=getenv("A_inv"); }
  if(getenv("REPLAY")){ repOn=true; FILE* f=fopen(getenv("REPLAY"),"r"); char b[256]; int v,hh; while(f&&fgets(b,256,f)) { unsigned q; if(sscanf(b,"R%u,%d,%d",&q,&v,&hh)==3){ static long last=-1; long gap= last<0?1:(long)((q-(unsigned)last)&4095u); if(gap<1||gap>2000) gap=1; for(long k=1;k<gap;k++) rep.push_back(rep.empty()?std::make_pair(v,hh):rep.back()); last=q; rep.push_back({v,hh}); } else if(sscanf(b,"R%d,%d",&v,&hh)==2) rep.push_back({v,hh}); } if(f) fclose(f); tEnd=rep.size()/256.0; }
  setup();
  if(AGENT){ uint64_t next=0; while(true){ loop(); if(g_tick) g_tick(g_us/1e6); if(g_us>=next){ next=g_us+10000; const double t=g_us/1e6; if(!agentStep(t)) break; if(evs.size()>40){ size_t w=0; for(size_t i=0;i<evs.size();i++) if(evs[i].t>t-10.0) evs[w++]=evs[i]; evs.resize(w); } } } agentReport(); return 0; }
  while (g_us < (uint64_t)(tEnd*1e6)) { loop(); if(g_tick) g_tick(g_us/1e6); }
  if (getenv("NVS_OUT")) { FILE* f=fopen(getenv("NVS_OUT"),"wb");
    for (auto& kv: Preferences::store()) { uint32_t kl=kv.first.size(), vl=kv.second.size();
      fwrite(&kl,4,1,f); fwrite(kv.first.data(),1,kl,f); fwrite(&vl,4,1,f); fwrite(kv.second.data(),1,vl,f); }
    fclose(f); }
  if (getenv("PREF_OUT")) { FILE* f=fopen(getenv("PREF_OUT"),"wb"); auto it=Preferences::store().find("train"); if(f){ if(it!=Preferences::store().end()) fwrite(it->second.data(),1,it->second.size(),f); fclose(f);} }
}
