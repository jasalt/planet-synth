// CoreMIDI input for macOS; see midi.hpp. The queue is in midi.cpp.
#ifdef __APPLE__
#include "host/midi.hpp"

#include <CoreMIDI/CoreMIDI.h>

#include <mutex>
#include <string>

namespace planet::midi
{
  namespace
  {
    std::mutex mu; // open/close/connect (control side only)
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    std::string err, src_list;

    // On CoreMIDI's thread. MIDI 1.0 protocol: channel messages come as one
    // word each, without running status.
    void receive(MIDIEventList const *list)
    {
      MIDIEventPacket const *p = list->packet;
      for(UInt32 i = 0; i < list->numPackets; ++i, p = MIDIEventPacketNext(p))
        for(UInt32 k = 0; k < p->wordCount;)
        {
          UInt32 const w = p->words[k];
          int const type = int(w >> 28), channel = int(w >> 16 & 15), a = int(w >> 8 & 127), b = int(w & 127);
          if(type == 2) switch(w >> 20 & 15)
          {
            case 0x9: send(b ? note_on : note_off, channel, a, b); break;
            case 0x8: send(note_off, channel, a, b); break;
            case 0xB: send(cc, channel, a, b); break;
            case 0xE: send(pitch_bend, channel, (b << 7 | a) - 8192, 0); break;
            default: break;
          }
          // Words per message, by type.
          constexpr int words[] = { 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
          k += UInt32(words[type]);
        }
    }

    bool fail(char const *what, OSStatus s)
    {
      err = std::string(what) + ": error " + std::to_string(s);
      if(client) MIDIClientDispose(client); // also its ports
      client = 0;
      port = 0;
      return false;
    }

    std::string name_of(MIDIEndpointRef e)
    {
      CFStringRef s = nullptr;
      char text[256] = "?";
      if(MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s) == noErr && s)
      {
        CFStringGetCString(s, text, sizeof text, kCFStringEncodingUTF8);
        CFRelease(s);
      }
      return text;
    }
  }

  bool open()
  {
    std::lock_guard<std::mutex> l{ mu };
    if(client) return true;
    if(OSStatus s = MIDIClientCreate(CFSTR("planet-synth"), nullptr, nullptr, &client); s != noErr)
      return fail("MIDIClientCreate", s);
    if(OSStatus s = MIDIInputPortCreateWithProtocol(client, CFSTR("in"), kMIDIProtocol_1_0, &port,
                                                    ^(MIDIEventList const *list, void *) { receive(list); });
       s != noErr)
      return fail("MIDIInputPortCreateWithProtocol", s);
    return true;
  }

  void close()
  {
    std::lock_guard<std::mutex> l{ mu };
    if(client) MIDIClientDispose(client);
    client = 0;
    port = 0;
  }

  bool is_open()
  {
    std::lock_guard<std::mutex> l{ mu };
    return client != 0;
  }

  int connect_all()
  {
    std::lock_guard<std::mutex> l{ mu };
    if(!client) return 0;
    int n = 0;
    for(ItemCount i = 0, all = MIDIGetNumberOfSources(); i < all; ++i)
      if(MIDIPortConnectSource(port, MIDIGetSource(i), nullptr) == noErr) ++n;
    return n;
  }

  char const *sources()
  {
    std::lock_guard<std::mutex> l{ mu };
    src_list.clear();
    if(client)
      for(ItemCount i = 0, all = MIDIGetNumberOfSources(); i < all; ++i)
        src_list += std::to_string(i) + " " + name_of(MIDIGetSource(i)) + "\n";
    return src_list.c_str();
  }

  char const *error() { return err.c_str(); }

  // When the process exits. Last in the file, so it runs before the state above
  // is destroyed.
  namespace
  {
    struct closer
    {
      ~closer() { close(); }
    } const at_exit;
  }
}
#endif
