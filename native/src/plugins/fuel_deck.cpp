#include "plugin_factory.h"
#include "diagnostic_gateway.h"
#include "diagnostic_worker.h"
#include "gauge_coexistence.h"
#include "gauge_core.h"
#include "gauge_preferences.h"
#include "fuel_frame.h"
#include "fuel_blend.h"
#include <math.h>
#include <stdio.h>
#include <sys/wait.h>

namespace {
const char worker[]="/var/opt/hmi/data/ID5/Plugins/FuelDeck/fueldeck-collector-qnx";
const char gatewayFile[]="/var/opt/hmi/data/ID5/Plugins/FuelDeck/gateway-ip.txt";
const char prefsFile[]="/var/opt/hmi/data/ID5/FuelDeck.prefs";
const unsigned pollKey=0x4655454cu;
const double kLitersPerGallon=3.785411784;
const unsigned kDigitBase=58210u;   /* image ids 58210..58222: '0'-'9', '.', '-', blank */
const unsigned kTargets[]={30,40,50};
const unsigned kTargetCount=sizeof kTargets/sizeof kTargets[0];
/* Settings bounds (E85 and 91 ethanol in percent; tank in tenths of a liter). */
const unsigned kE85Min=51,kE85Max=100, kPumpMin=0,kPumpMax=15, kTankMin=300,kTankMax=800;

unsigned clampu(int v, unsigned lo, unsigned hi) {
    return v<(int)lo ? lo : v>(int)hi ? hi : (unsigned)v;
}
}

class FuelDeck : public bmw::PluginApp {
    int socket_;
    pid_t child_;
    unsigned generation_;
    bool visible_, stopping_;
    uint64_t opened_, retry_;
    fuel_frame frame_;
    char displayed_[6][64];
    char heroStr_[2][8];
    unsigned targetIdx_, e85_, pump_, tankTenthL_;

    void reap() {
        if (child_<=0) return;
        pid_t ended=waitpid(child_,0,WNOHANG);
        if (ended==child_ || (ended<0 && errno==ECHILD)) { child_=-1; stopping_=false; }
    }
    void stopWorker() {
        reap();
        if (child_>0 && !stopping_) { kill(child_,SIGTERM); stopping_=true; }
    }
    void shutdown() {
        visible_=false; ++generation_; stopWorker();
        if (socket_>=0) close(socket_);
        socket_=-1;
    }
    void postPoll() {
        bmw::Parcel parcel;
        parcel.writeUInt32(pollKey);
        parcel.writeUInt32(generation_);
        post(bmw::Message(0x40000003u,parcel),visible_ ? 150u : 250u);
    }
    void model(unsigned id, const char* value) { updateModel(id,bmw::BasicString<char>(value)); }
    void text(unsigned slot, const char* value) {
        if (strcmp(displayed_[slot],value)) {
            snprintf(displayed_[slot],sizeof displayed_[slot],"%s",value);
            model(50u+slot,value);
        }
    }
    /* Hero gallon figure as four right-aligned digit tiles (base model = leftmost cell). */
    void heroCells(unsigned base, unsigned slot, const char* value) {
        if (!strcmp(heroStr_[slot],value)) return;
        snprintf(heroStr_[slot],sizeof heroStr_[slot],"%s",value);
        const unsigned len=(unsigned)strlen(value);
        for (unsigned i=0;i<4;++i) {
            const char c=(len<=4 && i+len>=4) ? value[i+len-4] : ' ';
            const unsigned idx=(c>='0'&&c<='9') ? (unsigned)(c-'0') : c=='.' ? 10u : c=='-' ? 11u : 12u;
            updateModel(base+i,bmw::ImageID(kDigitBase+idx));
        }
    }

    void loadSettings() {
        targetIdx_=2; e85_=85; pump_=10; tankTenthL_=520;
        FILE* f=fopen(prefsFile,"rb");
        if (!f) return;
        unsigned char d[8];
        bool ok=fread(d,1,sizeof d,f)==sizeof d && fgetc(f)==EOF && !ferror(f) &&
                d[0]=='F' && d[1]==1 && d[2]<kTargetCount &&
                d[3]>=kE85Min && d[3]<=kE85Max && d[4]<=kPumpMax;
        fclose(f);
        if (!ok) return;
        unsigned tank=((unsigned)d[5]<<8)|d[6];
        if (tank<kTankMin || tank>kTankMax) return;
        targetIdx_=d[2]; e85_=d[3]; pump_=d[4]; tankTenthL_=tank;
    }
    void saveSettings() {
        const unsigned char d[8]={'F',1,(unsigned char)targetIdx_,(unsigned char)e85_,
            (unsigned char)pump_,(unsigned char)(tankTenthL_>>8),(unsigned char)(tankTenthL_&0xff),0};
        savePersistentBytes(prefsFile,d,sizeof d);
    }
    void showTarget() {
        char v[64]; snprintf(v,sizeof v,"Target E%u",kTargets[targetIdx_]); model(56u,v);
    }
    void showSettings() {
        char v[64];
        snprintf(v,sizeof v,"E85 pump: %u%%",e85_); model(57u,v);
        snprintf(v,sizeof v,"91 octane: %u%%",pump_); model(58u,v);
        snprintf(v,sizeof v,"Tank: %.1f L",tankTenthL_/10.0); model(59u,v);
    }

    bool fresh(unsigned i, double lo, double hi, uint64_t now) const {
        return frame_.sample[i]>=opened_ && frame_.sample[i]<=now &&
               now-frame_.sample[i]<FUEL_STALE_MS && frame_.value[i]>=lo && frame_.value[i]<=hi;
    }
    void tick() {
        reap();
        if (!visible_ || socket_<0) return;
        const uint64_t now=bd_mono_ms();
        if (child_<=0 && now>=retry_) {
            const DiagnosticGateway gateway(gatewayFile);
            const char* args[]={worker,"--host",gateway.host(),0};
            child_=launch(args,-1);
            retry_=now+2000;
        }
        for (unsigned i=0;i<8;++i) {
            fuel_frame candidate;
            struct sockaddr_in peer;
            socklen_t size=sizeof peer;
            ssize_t length=recvfrom(socket_,&candidate,sizeof candidate,0,
                reinterpret_cast<struct sockaddr*>(&peer),&size);
            if (length<0) break;
            if (length==sizeof candidate && ntohs(peer.sin_port)==FUEL_ACTIVE_PORT && !stopping_)
                frame_=candidate;
        }
        const bool haveLevel=fresh(FUEL_LEVEL,0,100,now);
        const bool haveEth=fresh(FUEL_ETHANOL,0,100,now);
        char v[64];
        if (haveLevel && haveEth) {
            fuel_blend_input in;
            in.tank_capacity_l=tankTenthL_/10.0;
            in.current_fuel_l=frame_.value[FUEL_LEVEL]/100.0*in.tank_capacity_l;
            in.current_ethanol_pct=frame_.value[FUEL_ETHANOL];
            in.target_ethanol_pct=kTargets[targetIdx_];
            in.e85_ethanol_pct=e85_;
            in.pump_ethanol_pct=pump_;
            fuel_blend_result r=fuel_blend(in);
            snprintf(v,sizeof v,"%.1f",r.e85_liters/kLitersPerGallon); heroCells(70u,0,v);
            snprintf(v,sizeof v,"%.1f",r.pump_liters/kLitersPerGallon); heroCells(74u,1,v);
            snprintf(v,sizeof v,"%.1f gal",in.current_fuel_l/kLitersPerGallon); text(2,v);
            snprintf(v,sizeof v,"E%.0f",frame_.value[FUEL_ETHANOL]); text(3,v);
            snprintf(v,sizeof v,"%.0f%%",frame_.value[FUEL_LEVEL]); text(4,v);
            snprintf(v,sizeof v,"E%.0f",r.resulting_ethanol_pct); text(5,v);
        } else {
            heroCells(70u,0,"--"); heroCells(74u,1,"--"); text(5,"--");
            if (haveLevel) {
                snprintf(v,sizeof v,"%.1f gal",frame_.value[FUEL_LEVEL]/100.0*tankTenthL_/10.0/kLitersPerGallon); text(2,v);
                snprintf(v,sizeof v,"%.0f%%",frame_.value[FUEL_LEVEL]); text(4,v);
            } else { text(2,"--"); text(4,"--"); }
            if (haveEth) { snprintf(v,sizeof v,"E%.0f",frame_.value[FUEL_ETHANOL]); text(3,v); }
            else text(3,"--");
        }
    }

    bool visibility(const bmw::Parcel& e) {
        bool nv;
        if (e.readBool(nv) && nv!=visible_) {
            visible_=nv;
            memset(&frame_,0,sizeof frame_);
            opened_=bd_mono_ms();
            retry_=0;
            if (!visible_) stopWorker();
            else tick();
        }
        return true;
    }
    template <unsigned Index> bool setTarget(const bmw::Parcel&) {
        targetIdx_=Index; saveSettings(); showTarget(); tick();
        return true;
    }
    template <int Delta> bool adjE85(const bmw::Parcel&) {
        e85_=clampu((int)e85_+Delta,kE85Min,kE85Max); saveSettings(); showSettings(); return true;
    }
    template <int Delta> bool adjPump(const bmw::Parcel&) {
        pump_=clampu((int)pump_+Delta,kPumpMin,kPumpMax); saveSettings(); showSettings(); return true;
    }
    template <int Delta> bool adjTank(const bmw::Parcel&) {
        tankTenthL_=clampu((int)tankTenthL_+Delta,kTankMin,kTankMax); saveSettings(); showSettings(); return true;
    }

public:
    FuelDeck(bmw::IDispatcher& dispatcher, bmw::BasicString<char> name,
             unsigned major, unsigned minor, bmw::RHMIInterfaceVersion version,
             const bmw::Bundle& config, const bmw::Bundle& resources)
        : PluginApp(dispatcher,name,major,minor,version,config,resources),socket_(-1),
          child_(-1),generation_(0),visible_(false),stopping_(false),opened_(0),retry_(0),
          targetIdx_(2),e85_(85),pump_(10),tankTenthL_(520) {}

    virtual ~FuelDeck() { shutdown(); }
    virtual bool onFinalize() { shutdown(); return true; }
    virtual bool onInit() {
        shutdown();
        memset(displayed_,0,sizeof displayed_);
        memset(heroStr_,0,sizeof heroStr_);
        memset(&frame_,0,sizeof frame_);
        loadSettings();
        socket_=gauge_bind(FUEL_PORT);
        typedef bmw::Delegate<bool,const bmw::Parcel&> Handler;
        Handler h; h.m_obj=this;
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::visibility>; addHandler(100u,11u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::setTarget<0> >; addHandler(41u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::setTarget<1> >; addHandler(42u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::setTarget<2> >; addHandler(43u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjE85<-1> >; addHandler(80u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjE85<1> >; addHandler(81u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjPump<-1> >; addHandler(82u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjPump<1> >; addHandler(83u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjTank<-5> >; addHandler(84u,h);
        h.m_exec=&Handler::execImpl<FuelDeck,&FuelDeck::adjTank<5> >; addHandler(85u,h);
        for (unsigned i=2;i<6;++i) text(i,"--");
        heroCells(70u,0,"--"); heroCells(74u,1,"--");
        showTarget();
        showSettings();
        if (socket_>=0) postPoll();
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key!=pollKey) return PluginApp::invokeDataUpdate(key,data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation==generation_ && socket_>=0) { tick(); postPoll(); }
        return true;
    }
};

extern "C" {
PluginAppInfo pluginAppInfo={1,"FuelDeck","owner-development",1,
                             create_app<FuelDeck>,destroy_app};
}
