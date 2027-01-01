// midi — Linux ALSA sequencer adapter. Ports are enumerated from the running
// sequencer; output is connected to a named client:port when supplied to open().
#include <cppux/abi/syslib.hpp>
#include <algorithm>
#include <string>
#include <cstdlib>
#include <mutex>
#if defined(CXSYS_LINUX) && defined(CX_HAVE_ALSA)
#include <alsa/asoundlib.h>
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace {
#if defined(CXSYS_LINUX) && defined(CX_HAVE_ALSA)
snd_seq_t* g_seq = nullptr;
std::mutex g_seq_mutex;
int g_source_port = -1;
std::string g_destination;

void close_seq() {
  if (g_seq) snd_seq_close(g_seq);
  g_seq = nullptr; g_source_port = -1; g_destination.clear();
}
bool open_seq() {
  if (g_seq) return true;
  if (snd_seq_open(&g_seq, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0) { g_seq = nullptr; return false; }
  snd_seq_set_client_name(g_seq, "CPPUX MIDI");
  g_source_port = snd_seq_create_simple_port(g_seq, "CPPUX output",
    SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
    SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
  if (g_source_port < 0) { close_seq(); return false; }
  return true;
}

value list_ports() {
  if (!open_seq()) return unsupported("ALSA sequencer is not available");
  value out = value::array();
  snd_seq_client_info_t* ci; snd_seq_port_info_t* pi;
  snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
  snd_seq_client_info_set_client(ci, -1);
  while (snd_seq_query_next_client(g_seq, ci) >= 0) {
    const int client = snd_seq_client_info_get_client(ci);
    snd_seq_port_info_set_client(pi, client); snd_seq_port_info_set_port(pi, -1);
    while (snd_seq_query_next_port(g_seq, pi) >= 0) {
      const unsigned caps = snd_seq_port_info_get_capability(pi);
      if (!(caps & (SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ))) continue;
      const int port = snd_seq_port_info_get_port(pi);
      const char* name = snd_seq_port_info_get_name(pi);
      out.push(rec({{"client", value(client)}, {"port", value(port)},
                    {"name", value(name ? name : "")},
                    {"id", value(std::to_string(client) + ":" + std::to_string(port))}}));
    }
  }
  return out;
}

value connect_destination(const std::string& name) {
  if (name.empty()) return ok({{"connected", value(false)}});
  snd_seq_addr_t addr{};
  if (snd_seq_parse_address(g_seq, &addr, name.c_str()) < 0) return invalid("MIDI destination must be ALSA client:port");
  if (snd_seq_connect_to(g_seq, g_source_port, addr.client, addr.port) < 0) return ioerr("cannot connect MIDI output to " + name);
  g_destination = name;
  return ok({{"connected", value(true)}, {"destination", value(name)}});
}

value output_event(snd_seq_event_t& ev) {
  if (!g_seq || g_source_port < 0) return fail("invalid", "call midi.open([client:port]) first");
  snd_seq_ev_set_source(&ev, g_source_port);
  snd_seq_ev_set_subs(&ev);
  snd_seq_ev_set_direct(&ev);
  int rc = snd_seq_event_output_direct(g_seq, &ev);
  if (rc < 0) return ioerr(std::string("ALSA MIDI output: ") + snd_strerror(rc));
  return ok();
}

bool channel_arg(const value* a, size_t n, size_t index, int& channel) {
  if (index >= n || !a[index].is_num()) return false;
  channel = int(a[index].as_num()); return channel >= 0 && channel <= 15;
}
bool midi_arg(const value* a, size_t n, size_t index, int max, int& out) {
  if (index >= n || !a[index].is_num()) return false;
  out = int(a[index].as_num()); return out >= 0 && out <= max;
}

value call(std::string_view m, const value* a, size_t n) {
  std::lock_guard<std::mutex> state_lock(g_seq_mutex);
  if (m == "available") {
    snd_seq_t* seq = nullptr; int rc = snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, 0);
    if (seq) snd_seq_close(seq);
    return value(rc >= 0);
  }
  if (m == "ports") return list_ports();
  if (m == "open") {
    if (n > 0 && !a[0].is_str()) return invalid("open([ALSA client:port destination])");
    if (!open_seq()) return unsupported("ALSA sequencer is not available");
    return connect_destination(n ? a[0].as_str() : "");
  }
  if (m == "learn") return unsupported("midi.learn: ALSA input/learn callback support is not included in sequencer output v1");
  if (m == "send") {
    if (n < 4 || !a[0].is_str()) return invalid("send(type, channel, data1, data2)");
    const std::string type = a[0].as_str();
    int ch=0, d1=0, d2=0;
    if (!channel_arg(a,n,1,ch) || !midi_arg(a,n,2,127,d1) || !midi_arg(a,n,3,127,d2)) return invalid("invalid MIDI channel/data values");
    snd_seq_event_t ev{}; snd_seq_ev_clear(&ev); ev.type = type == "note_on" ? SND_SEQ_EVENT_NOTEON :
      type == "note_off" ? SND_SEQ_EVENT_NOTEOFF : type == "cc" ? SND_SEQ_EVENT_CONTROLLER : SND_SEQ_EVENT_NONE;
    if (ev.type == SND_SEQ_EVENT_NONE) return invalid("send type must be note_on, note_off, or cc");
    ev.data.note.channel = ch; ev.data.note.note = d1; ev.data.note.velocity = d2;
    if (ev.type == SND_SEQ_EVENT_CONTROLLER) { ev.data.control.channel = ch; ev.data.control.param = d1; ev.data.control.value = d2; }
    return output_event(ev);
  }
  if (m == "note_on" || m == "note_off") {
    int ch=0, note=0, velocity=0;
    if (n < 3 || !channel_arg(a,n,0,ch) || !midi_arg(a,n,1,127,note) || !midi_arg(a,n,2,127,velocity))
      return invalid(std::string(m) + "(channel 0..15, note 0..127, velocity 0..127)");
    snd_seq_event_t ev{}; snd_seq_ev_clear(&ev);
    if (m == "note_on") snd_seq_ev_set_noteon(&ev,ch,note,velocity);
    else snd_seq_ev_set_noteoff(&ev,ch,note,velocity);
    return output_event(ev);
  }
  if (m == "cc") {
    int ch=0, cc=0, v=0;
    if (n < 3 || !channel_arg(a,n,0,ch) || !midi_arg(a,n,1,127,cc) || !midi_arg(a,n,2,127,v)) return invalid("cc(channel, controller, value)");
    snd_seq_event_t ev{}; snd_seq_ev_clear(&ev); snd_seq_ev_set_controller(&ev,ch,cc,v); return output_event(ev);
  }
  if (m == "pitch_bend") {
    int ch=0; if (n < 2 || !channel_arg(a,n,0,ch) || !a[1].is_num()) return invalid("pitch_bend(channel, -8192..8191)");
    int v=int(a[1].as_num()); if(v < -8192 || v > 8191) return invalid("pitch bend outside -8192..8191");
    snd_seq_event_t ev{}; snd_seq_ev_clear(&ev); snd_seq_ev_set_pitchbend(&ev,ch,v); return output_event(ev);
  }
  if (m == "clock") {
    snd_seq_event_t ev{}; snd_seq_ev_clear(&ev); ev.type = SND_SEQ_EVENT_CLOCK; return output_event(ev);
  }
  return unsupported(m);
}
bool probe() {
  snd_seq_t* seq = nullptr; int rc = snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, 0);
  if (seq) snd_seq_close(seq);
  return rc >= 0;
}
#else
value call(std::string_view m, const value*, size_t) {
  return unsupported(std::string(m) + ": this build has no ALSA sequencer development/runtime backend");
}
bool probe() { return false; }
#endif
}
void cppux_sys_register_midi(cppux::sys::facade& fx) {
  fx.add({"alsa-seq", probe, call, nullptr, [] {
    return rec({{"transport", value("ALSA sequencer")}, {"output", value(true)},
                {"input_learn", value(false)}, {"clock", value(true)}});
  }});
}
