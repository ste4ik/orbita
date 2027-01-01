"""Run the actual embedded command against fake Bluetooth devices."""
from pathlib import Path
import subprocess
import tempfile

command = (Path(__file__).resolve().parents[1] / 'src/hw/bt_command.h').read_text().split('R"BT(')[1].split(')BT"')[0]
mock = """
hcitool() { :; }
sleep() { /bin/sleep 0.003; }
dbus_send() {
  case "$*" in
    *org.bluealsa*) if test -f ready; then echo /a2dpsnk/source; fi;;
    *GetManagedObjects*) cat devices;;
    *Device1.Connect)
      echo "$5" >> attempts
      if test "$5" = "$success"; then
        if test "$late" = 1; then
          (/bin/sleep 0.04; touch ready) >/dev/null 2>&1 &
          echo "Error org.bluez.Error.Failed: br-connection-unknown" >&2
          return 1
        fi
        touch ready
      fi;;
    *Device1.Disconnect) touch disconnected;;
    *Properties.Set*) echo "$*" >> props;;
  esac
}
"""
ids = ['dev_00_11_22_33_44_0'+str(i) for i in range(5)]
base = '/org/bluez/hci0/'
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for mode, count, success, expected, rc in [
        ('toggle', 4, 2, [3,2], 11), ('toggle', 4, -1, [3,2,0], 10),
        ('toggle', 0, -1, [], 10), ('cancel', 4, -1, [], 0),
        ('toggle', 1, 0, [0], 11), ('late', 1, 0, [0], 11)]:
        (root/'devices').write_text(''.join(
            f'  object path "{base}{dev}"\n string "Paired"\n variant boolean true\n string "0000110a-"\n'
            for dev in ids[:count]))
        (root/'recent').write_text(''.join(ids[i]+'\n' for i in [4,3,3,2]))
        for f in ['attempts','props']:
            (root/f).write_text('')
        (root/'ready').unlink(missing_ok=True)
        body = mock + 'late=' + str(int(mode=='late')) + '\n' + 'success=' + base + ids[success] + '\n' + command.replace('dbus-send','dbus_send').replace('/data/pulsar/bt_recent','recent')
        result = subprocess.run(['/bin/sh','-c',body,'test','toggle' if mode=='late' else mode],cwd=root,timeout=3)
        calls = (root/'attempts').read_text().splitlines()
        assert not (root/'disconnected').exists()
        assert calls == [base+ids[i] for i in expected], calls
        assert result.returncode == rc
        assert ('Discoverable variant:boolean:true' in (root/'props').read_text()) == (rc == 10)
print('Bluetooth reconnect: 6 cases passed')
