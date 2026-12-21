#!/bin/sh
# Tests ports_from_json (USB port detection) with compact JSON, pretty JSON, and "no board".
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$HERE")"
. "$ROOT/scripts/common.sh"
fails=0
expect() { if [ "$2" != "$3" ]; then echo "FAIL $1: expected [$3] got [$2]"; fails=$((fails + 1)); fi; }

compact='{"detected_ports":[{"port":{"address":"/dev/cu.Bluetooth-Incoming-Port","protocol":"serial","properties":{}}},{"port":{"address":"/dev/cu.usbserial-1120","protocol":"serial","properties":{"pid":"0x7523","vid":"0x1A86"}}},{"port":{"address":"/dev/cu.LEGOHub","protocol":"serial","properties":{}}},{"port":{"address":"/dev/ttyACM0","protocol":"serial","properties":{"pid":"0x1001","vid":"0x303A"}}},{"port":{"address":"/dev/cu.other","protocol":"serial","properties":{"pid":"0x0001","vid":"0x05AC"}}}]}'
expect "compact" "$(printf '%s' "$compact" | ports_from_json | tr '\n' ' ')" "/dev/cu.usbserial-1120 /dev/ttyACM0 "

pretty='{
  "detected_ports": [
    { "port": { "address": "/dev/cu.debug-console", "protocol": "serial", "properties": {} } },
    { "port": {
        "address": "/dev/ttyUSB0",
        "protocol": "serial",
        "properties": {
          "pid": "0xEA60",
          "vid": "0x10C4"
        } } }
  ]
}'
expect "pretty" "$(printf '%s' "$pretty" | ports_from_json | tr '\n' ' ')" "/dev/ttyUSB0 "
expect "none" "$(printf '%s' '{"detected_ports":[]}' | ports_from_json)" ""
expect "garbage" "$(printf 'not json' | ports_from_json)" ""
expect "path with space" "$(printf '%s' '{"port":{"address":"/dev/cu.my board","properties":{"vid":"0x1A86"}}}' | ports_from_json)" "/dev/cu.my board"

if [ "$fails" = 0 ]; then echo "PORT TESTS PASSED"; else exit 1; fi
