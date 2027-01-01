#include "bt_audio.h"
#include "../core/log.h"
#include <dlfcn.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <fstream>
#include <sys/wait.h>
#include <signal.h>

// Route only the known Mini 2 receiver. Never touch the system ALSA configuration.
static bool route_audio() {
  pid_t pid=fork();
  if(!pid) {
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK,&empty,nullptr);
    execl("/bin/sh","sh","-c",R"SH(
set -eu
bin=/usr/bin/bluealsa-aplay
pid=$(pidof bluealsa-aplay)
case "$pid" in *[!0-9]*|'') exit 1;; esac
args=$(tr '\000' ' ' < /proc/$pid/cmdline)
case "$args" in
  "$bin -M disable -S -D orbita_bt ") exit 0;;
  "$bin -M disable -S ") ;;
  *) exit 1;;
esac
dir=$(mktemp -d /tmp/orbita-audio.XXXXXX)
cat > "$dir/asound.conf" <<'PCM'
</usr/share/alsa/alsa.conf>
pcm.orbita_bt {
 type softvol
 slave.pcm "default"
 control { name "OrbitaBT Playback Volume" card 0 }
 min_dB -40.0
 max_dB 0.0
 resolution 256
}
PCM
ALSA_CONFIG_PATH="$dir/asound.conf" aplay -q -D orbita_bt -t raw -f S16_LE -c 2 -r 44100 -d 1 /dev/zero
test "$(pidof bluealsa-aplay)" = "$pid"
kill -TERM "$pid"
for i in 1 2 3 4 5 6 7 8 9 10; do
  kill -0 "$pid" 2>/dev/null || break
  sleep 0.1
done
if pidof bluealsa-aplay >/dev/null; then exit 1; fi
ALSA_CONFIG_PATH="$dir/asound.conf" setsid "$bin" -M disable -S -D orbita_bt </dev/null >/dev/null 2>&1 &
sleep 1
if ! pidof bluealsa-aplay >/dev/null; then
  setsid "$bin" -M disable -S </dev/null >/dev/null 2>&1 &
  exit 1
fi
)SH",(char*)nullptr);
    _exit(127);
  }
  int status;
  return pid>0 && waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status);
}

static void remember(const std::string& path) {
  auto pos=path.find("/dev_");
  if(pos==std::string::npos) return;
  auto dev=path.substr(pos+1,21);
  const std::string file="/data/pulsar/bt_recent";
  std::ifstream in(file);
  std::string line, data=dev+"\n";
  int count=1;
  while(count<3 && in>>line) {
    if(line==dev) continue;
    data+=line+"\n";
    ++count;
  }
  auto tmp=file+".new";
  std::ofstream out(tmp);
  out<<data;
  out.close();
  if(out) rename(tmp.c_str(),file.c_str());
}


namespace cs {
namespace {
// libdbus has no GLib dependency, so it coexists with the media engine.
struct Bus {
  using P=void*;
  struct alignas(8) Iter { unsigned char storage[128]{}; };
  P lib=dlopen("libdbus-1.so.3", RTLD_NOW|RTLD_LOCAL);
  template<class T> T sym(const char* n) { return lib ? reinterpret_cast<T>(dlsym(lib,n)) : nullptr; }
#define DB(name,type) using name##_t=type; name##_t name=sym<name##_t>("dbus_" #name)
  DB(threads_init_default,int(*)());
  DB(bus_get_private,P(*)(int,P));
  DB(connection_set_exit_on_disconnect,void(*)(P,int));
  DB(connection_close,void(*)(P));
  DB(connection_unref,void(*)(P));
  DB(message_new_method_call,P(*)(const char*,const char*,const char*,const char*));
  DB(connection_send_with_reply_and_block,P(*)(P,P,int,P));
  DB(message_unref,void(*)(P));
  DB(message_iter_init,int(*)(P,Iter*));
  DB(message_iter_next,int(*)(Iter*));
  DB(message_iter_recurse,void(*)(Iter*,Iter*));
  DB(message_iter_get_arg_type,int(*)(Iter*));
  DB(message_iter_get_basic,void(*)(Iter*,P));
  DB(message_iter_init_append,void(*)(P,Iter*));
  DB(message_iter_append_basic,int(*)(Iter*,int,const void*));
  DB(message_iter_open_container,int(*)(Iter*,int,const char*,Iter*));
  DB(message_iter_close_container,int(*)(Iter*,Iter*));
#undef DB
  P bus=nullptr;
  bool open() {
    if(!threads_init_default || !bus_get_private || !connection_set_exit_on_disconnect ||
       !connection_close || !connection_unref || !message_new_method_call || !message_unref ||
       !connection_send_with_reply_and_block || !message_iter_init || !message_iter_next ||
       !message_iter_recurse || !message_iter_get_arg_type || !message_iter_get_basic ||
       !message_iter_init_append || !message_iter_append_basic || !message_iter_open_container ||
       !message_iter_close_container || !threads_init_default()) return false;
    bus=bus_get_private(1,nullptr);
    if(bus) connection_set_exit_on_disconnect(bus,0);
    return bus;
  }
  ~Bus(){ if(bus){connection_close(bus); connection_unref(bus);} }
  using Ref=std::unique_ptr<void,void(*)(void*)>;
  Ref ref(P p) {return Ref(p,message_unref);}
  bool set(const std::string& path,const char* key,int val) {
    auto req=ref(message_new_method_call("org.bluealsa",path.c_str(),"org.freedesktop.DBus.Properties","Set"));
    if(!req) return false;
    const char *iface="org.bluealsa.PCM1";
    bool soft=std::string(key)=="SoftVolume";
    uint16_t volume=val;
    Iter a,v;
    message_iter_init_append(req.get(),&a);
    if(!message_iter_append_basic(&a,'s',&iface)||!message_iter_append_basic(&a,'s',&key)||
       !message_iter_open_container(&a,'v',soft?"b":"q",&v)||
       !message_iter_append_basic(&v,soft?'b':'q',soft?(P)&val:(P)&volume)||
       !message_iter_close_container(&a,&v)) return false;
    return !!ref(connection_send_with_reply_and_block(bus,req.get(),500,nullptr));
  }
  std::string property(const std::string& path,const char* iface,const char* key) {
    auto q=ref(message_new_method_call("org.bluez",path.c_str(),"org.freedesktop.DBus.Properties","Get"));
    if(!q) return {};
    Iter a,v;
    message_iter_init_append(q.get(),&a);
    if(!message_iter_append_basic(&a,'s',&iface)||!message_iter_append_basic(&a,'s',&key)) return {};
    auto r=ref(connection_send_with_reply_and_block(bus,q.get(),400,nullptr));
    if(!r||!message_iter_init(r.get(),&a)||message_iter_get_arg_type(&a)!='v') return {};
    message_iter_recurse(&a,&v);
    int t=message_iter_get_arg_type(&v);
    if(t!='o'&&t!='s') return {};
    const char* text=nullptr;
    message_iter_get_basic(&v,&text);
    return text?text:"";
  }
  void control(const std::string& path,BtAudio::Command cmd) {
    auto pos=path.find("/hci0/dev_");
    if(pos==std::string::npos) return;
    std::string dev="/org/bluez"+path.substr(pos,path.find('/',pos+6)-pos);
    auto player=property(dev,"org.bluez.MediaControl1","Player");
    auto status=cmd!=BtAudio::Command::Toggle || player.empty()?"":property(player,"org.bluez.MediaPlayer1","Status");
    const char* method=cmd==BtAudio::Command::Next?"Next":cmd==BtAudio::Command::Previous?
      "Previous":cmd==BtAudio::Command::Play?"Play":cmd==BtAudio::Command::Pause?"Pause":status=="playing"?"Pause":"Play";
    auto req=ref(message_new_method_call("org.bluez",player.empty()?dev.c_str():player.c_str(),
            player.empty()?"org.bluez.MediaControl1":"org.bluez.MediaPlayer1",method));
    bool ok=req && !!ref(connection_send_with_reply_and_block(bus,req.get(),600,nullptr));
    LOGI("bt: AVRCP %s %s",method,ok?"sent":"failed");
  }
  bool active(const std::string& pcm) {
    auto pos=pcm.find("/hci0/dev_");
    if(pos==std::string::npos) return false;
    auto dev="/org/bluez"+pcm.substr(pos,pcm.find('/',pos+6)-pos);
    auto req=ref(message_new_method_call("org.bluez","/","org.freedesktop.DBus.ObjectManager","GetManagedObjects"));
    if(!req) return false;
    auto r=ref(connection_send_with_reply_and_block(bus,req.get(),400,nullptr));
    Iter root;
    if(!r || !message_iter_init(r.get(),&root)) return false;
    bool running=false;
    each(root,[&](const std::string& path,Iter& interfaces){
      if(path.find(dev+"/")!=0) return;
      each(interfaces,[&](const std::string& iface,Iter& props){
        if(iface!="org.bluez.MediaTransport1") return;
        each(props,[&](const std::string& key,Iter& value){
          if(key!="State" || message_iter_get_arg_type(&value)!='v') return;
          Iter v;
          message_iter_recurse(&value,&v);
          if(message_iter_get_arg_type(&v)!='s') return;
          const char* state=nullptr;
          message_iter_get_basic(&v,&state);
          if(state && std::string(state)=="active") running=true;
        });
      });
    });
    return running;
  }
  struct Pcm { std::string path; int volume=-1; bool soft=false; };
  template<class F> void each(Iter& arr,F fn) {
    if(message_iter_get_arg_type(&arr)!='a') return;
    Iter entry;
    message_iter_recurse(&arr,&entry);
    while(message_iter_get_arg_type(&entry)=='e') {
      Iter field;
      message_iter_recurse(&entry,&field);
      const char* k=nullptr;
      int type=message_iter_get_arg_type(&field);
      if(type!='s'&&type!='o') return;
      message_iter_get_basic(&field,&k);
      if(message_iter_next(&field)) fn(std::string(k),field);
      if(!message_iter_next(&entry)) break;
    }
  }
  Pcm find(const char* service,const std::string& match) {
    auto req=ref(message_new_method_call(service,"/org/bluealsa","org.freedesktop.DBus.ObjectManager","GetManagedObjects"));
    if(!req) return {};
    auto r=ref(connection_send_with_reply_and_block(bus,req.get(),500,nullptr));
    Iter root;
    if(!r || !message_iter_init(r.get(),&root)) return {};
    Pcm result;
    each(root,[&](const std::string& path,Iter& ifaces){
      if(path.find(match)==std::string::npos || !result.path.empty()) return;
      each(ifaces,[&](const std::string& iface,Iter& props){
        if(iface!="org.bluealsa.PCM1") return;
        int soft=0;
        uint16_t vol=65535;
        each(props,[&](const std::string& k,Iter& value){
          if(message_iter_get_arg_type(&value)!='v') return;
          Iter v;
          message_iter_recurse(&value,&v);
          int t=message_iter_get_arg_type(&v);
          if(t=='q' && k=="Volume") message_iter_get_basic(&v,&vol);
          if(t=='b' && k=="SoftVolume") message_iter_get_basic(&v,&soft);
        });
        if(vol!=65535) result={path,vol&127,!!soft};
      });
    });
    return result;
  }
};

}
int probe_bt_bus() {
  Bus bus;
  if(!bus.open()) return 2;
  for(int i=0;i<4;i++) {
    auto p=bus.find("org.bluealsa","/a2dpsnk/source");
    printf("BT level %d native=%d\n",p.volume,!p.soft);
    usleep(100000);
  }
  return 0;
}
BtAudio::~BtAudio() {
  stop_=true;
  if(worker_.joinable()) worker_.join();

}
void BtAudio::start(float v) {
  level_=std::clamp(int(std::lround(v*127)),0,127);

  worker_=std::thread([this]{run();});
}
void BtAudio::volume(float v) {
  int val=std::clamp(int(std::lround(v*127)),0,127);
  if(level_.exchange(val)!=val) { remote_=-1; local_=val; }
}
void BtAudio::command(Command cmd) {
  std::lock_guard<std::mutex> lock(queue_mu_);
  if(queue_.size()<8) queue_.push_back(cmd);
}
void BtAudio::run() {
  Bus b;
  if(!b.open()) { LOGW("bt: system bus unavailable"); return; }
  routed_=route_audio();
  LOGI("bt: ALSA route %s",routed_?"ready":"unavailable");
  std::string last;
  int inactive=0;
  int seen=-1;
  while(!stop_) {
    usleep(120000);
    auto p=b.find("org.bluealsa","/a2dpsnk/source");
    connected_=!p.path.empty();
    if(connected_ && b.active(p.path)) { playing_=true; inactive=0; }
    else if(!connected_ || ++inactive>=3) playing_=false;
    if(connected_ && p.path!=last) remember(p.path);
    std::deque<Command> pending;
    { std::lock_guard<std::mutex> lock(queue_mu_); pending.swap(queue_); }
    if(!p.path.empty()) for(auto cmd:pending) b.control(p.path,cmd);
    int want=local_.exchange(-1);
    if(p.path.empty()) { last.clear(); seen=-1; }
    else {
      if(p.path!=last || p.soft) {
        // Never jump to a phone's cached maximum on connection.
        if(want<0) want=std::min(p.volume,level_.load());
        if(want<level_ && local_<0) {level_=want; remote_=want;}
        LOGI("bt: absolute volume %d/127",want);
        last=p.path;
      }
      if(want>=0) {
        if(want!=p.volume && !b.set(p.path,"Volume",want*257)) {
          LOGW("bt: volume write failed"); last.clear();
        } else {
          seen=want;
          if(p.soft && !b.set(p.path,"SoftVolume",0)) LOGW("bt: native gain unavailable");
        }
      } else if(p.volume!=seen && local_<0) {
        seen=p.volume; level_=seen; remote_=seen;
      }
    }
  }
}
}
