#!/bin/bash
# ACI8800 bleibt hin und wieder das scan hängen ... muss ma mit timeout starten
sudo /usr/sbin/iw dev ap0 scan freq 2412 2417 2422 2427 2432 2437 2442 2447 2452 2457 2462 2467 2472 | grep -Po '^\s*SSID: \K.+'
