#pragma once
namespace cs {
// Static arguments only. BlueZ owns the timeouts even if our process exits.
// 10 = waiting for pairing, 11 = connected, 0 = idle.
constexpr const char *kBtCommand = R"BT(
set -e
prop() {
  dbus-send --system --print-reply --reply-timeout=1800 --dest=org.bluez /org/bluez/hci0 org.freedesktop.DBus.Properties."$1" string:org.bluez.Adapter1 "string:$2" ${3:+"variant:$3"}
}
setprop() { prop Set "$1" "$2" >/dev/null; }
close_window() {
  setprop Discoverable boolean:false
  setprop Pairable boolean:false
}
# bluetoothctl 5.70 can crash while enumerating AVRCP metadata on Mini 2.
# Select the active classic audio source, ignoring LE and unrelated links.
connected=
links=$(hcitool con)
for addr in $(printf '%s\n' "$links" | awk '$2 == "ACL" {print $3}'); do
  dev=/org/bluez/hci0/dev_$(echo "$addr" | tr ':' '_')
  if dbus-send --system --print-reply --reply-timeout=1800 --dest=org.bluez "$dev" org.freedesktop.DBus.Properties.Get string:org.bluez.Device1 string:UUIDs | grep -qi 0000110a-; then
    connected=$dev
    break
  fi
done
if [ "$1" = cancel ] && [ -z "$connected" ]; then close_window; exit 0; fi
if [ "$1" = check ]; then
  if [ -n "$connected" ]; then close_window; exit 11; fi
  if prop Get Discoverable | grep -q 'boolean true'; then exit 10; fi
  close_window
  exit 0
fi
if [ -n "$connected" ]; then
  close_window
  dbus-send --system --print-reply --reply-timeout=5000 --dest=org.bluez "$connected" org.bluez.Device1.Disconnect >/dev/null
  exit 0
fi
if prop Get Discoverable | grep -q 'boolean true'; then close_window; exit 0; fi
setprop Powered boolean:true
close_window
# Merge successful A2DP connections (newest first) with older BlueZ bonds.
# BlueZ does not expose historical timestamps for pre-upgrade pairings.
paired=$(dbus-send --system --print-reply --reply-timeout=1800 --dest=org.bluez / org.freedesktop.DBus.ObjectManager.GetManagedObjects |
  awk '
    function emit() { if (dev && paired && audio) print dev }
    /^ +object path "/ {
      emit(); dev=""; paired=audio=want=0
      if ($3 ~ /^"\/org\/bluez\/hci0\/dev_[0-9A-F_]+"$/) dev=substr($3,18,21)
    }
    /string "Paired"/ {want=1; next}
    want {paired=($0 ~ /boolean true/); want=0}
    /0000110a-/ {audio=1}
    END {emit()}')
recent=/data/pulsar/bt_recent
targets=$({ if [ -f "$recent" ]; then cat "$recent"; fi; echo "$paired"; } |
  awk -v valid="$paired" 'BEGIN {n=split(valid,a); for(i=1;i<=n;i++) ok[a[i]]=1}
    ok[$1] && !seen[$1]++ {print $1; if(++count==3) exit}')
for id in $targets; do
  dev=/org/bluez/hci0/$id
  if dbus-send --system --print-reply --reply-timeout=3000 --dest=org.bluez "$dev" org.bluez.Device1.ConnectProfile string:0000110a-0000-1000-8000-00805f9b34fb >/dev/null 2>&1; then
    exit 11
  fi
  # A D-Bus timeout alone does not cancel an in-flight BlueZ connection.
  dbus-send --system --print-reply --reply-timeout=700 --dest=org.bluez "$dev" org.bluez.Device1.Disconnect >/dev/null 2>&1 || :
done
setprop DiscoverableTimeout uint32:120
setprop PairableTimeout uint32:120
setprop Pairable boolean:true
setprop Discoverable boolean:true || { close_window; exit 1; }
exit 10
)BT";
}
