#!/bin/bash

# Aufruf nur noch mit SSID: ./connect_wifi.sh "MEINE_SSID"
SSID="$1"
IFACE="wlan0"
CONF="/tmp/wpa_supplicant.conf"
HOSTAPD_CONF="/etc/hostapd/hostapd.conf"

if [ -z "$SSID" ]; then
    echo "ERROR: Keine SSID angegeben" >&2
    exit 1
fi

echo "connecting to $SSID on $IFACE" >&2

# Passwort direkt aus hostapd.conf auslesen (ignoriert auskommentierte Zeilen)
PSK=$(grep -oP '^wpa_passphrase=\K.*' "$HOSTAPD_CONF")

# in der conf/wifi.conf können die passwörter mit SSID=encryped_passwort gespeichert werden
# encryped_passwort:
#        key() { awk '/^Serial/ {print $3}' /proc/cpuinfo; }
#        echo "pw: (ctrl+D, nicht enter drücken)" ; cat - | openssl enc -aes-256-cbc -pbkdf2 -a -A -pass file:<(key)
if [ -f "conf/wifi.conf" ] ; then
	key=$(awk '/^Serial/ {print $3}' /proc/cpuinfo)
	value=$(grep -m1 -oP "^\Q$SSID\E=\K.*" conf/wifi.conf)
	if [[ $key && $value ]] ; then
		pw=$(printf '%s' "$value" | openssl enc -d -aes-256-cbc -pbkdf2 -a -A -pass file:<(echo "$key"))
        PSK="$pw"
    fi
fi

# 1. AP stoppen & aufräumen (wichtig für stabilen AIC8800-Wechsel)
ifdown ap0
systemctl stop btcontrol-btavahi
#systemctl stop hostapd 2>/dev/null
#ip link set ap0 down 2>/dev/null
killall wpa_supplicant 2>/dev/null
rm -f /var/run/wpa_supplicant/$IFACE

# 2. Client-Interface hochfahren
ip link set "$IFACE" up
sleep 1

# 3. wpa_supplicant-Config im RAM (/tmp) bauen
cat << 'EOF' > "$CONF"
ctrl_interface=/var/run/wpa_supplicant
update_config=0
country=AT
EOF

if [ -z "$PSK" ]; then
    cat << EOF >> "$CONF"
network={
    ssid="$SSID"
    key_mgmt=NONE
}
EOF
else
    printf '%s\n' "$PSK" | wpa_passphrase "$SSID" | grep -v '#psk=' >> "$CONF"
fi

# 4. Verbinden und max. 15s warten
wpa_supplicant -B -i "$IFACE" -c "$CONF" >/dev/null 2>&1

CONNECTED=0
for i in $(seq 1 15); do
    STATE=$(wpa_cli -i "$IFACE" status 2>/dev/null | grep -Po '^wpa_state=\K.+')
    if [ "$STATE" = "COMPLETED" ]; then
        CONNECTED=1
        break
    fi
    sleep 1
done

# 5. Falls Verbindung fehlschlägt -> Fallback zurück auf Access Point!
if [ "$CONNECTED" -ne 1 ]; then
    echo "ERROR: Verbindung zu '$SSID' fehlgeschlagen -> Starte AP wieder" >&2
    wpa_cli -i "$IFACE" status >&2

    killall wpa_supplicant 2>/dev/null
    ip link set "$IFACE" down 2>/dev/null
    # ip link set ap0 up 2>/dev/null
    ifup ap0
    systemctl start hostapd
    exit 1
fi

# 6. IP per DHCP holen
if command -v dhclient >/dev/null 2>&1; then
    dhclient -r "$IFACE" 2>/dev/null
    dhclient "$IFACE"
elif command -v udhcpc >/dev/null 2>&1; then
    udhcpc -i "$IFACE" -n -q
elif command -v dhcpcd >/dev/null 2>&1; then
    dhcpcd -n "$IFACE"
fi

IP=$(ip -4 addr show "$IFACE" | grep -Po 'inet \K[\d.]+')
echo "OK:$IP"
exit 0

