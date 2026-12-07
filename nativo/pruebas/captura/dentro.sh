#!/usr/bin/env bash
# Dentro del aislamiento: levanta PipeWire con salidas nulas y un micrófono virtual que oye lo que suena en la salida
# predeterminada, y corre el programa.
set -euo pipefail
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d"; chmod 700 "$XDG_RUNTIME_DIR"
cat > "$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/90-sin-hardware.conf" <<'CONF'
wireplumber.profiles = {
  main = { monitor.alsa = disabled, monitor.alsa-midi = disabled, monitor.bluez = disabled, monitor.bluez-midi = disabled,
           monitor.v4l2 = disabled, monitor.libcamera = disabled, support.logind = disabled }
}
CONF
pipewire > /tmp/pipewire.log 2>&1 & sleep 0.5
wireplumber > /tmp/wireplumber.log 2>&1 & sleep 1
pipewire-pulse > /tmp/pulse.log 2>&1 &
for _ in $(seq 50); do pactl info > /dev/null 2>&1 && break; sleep 0.1; done
for s in auriculares parlantes micro; do
  pactl load-module module-null-sink sink_name=$s rate=48000 channels=2 sink_properties=device.description=$s > /dev/null
done
pactl load-module module-remap-source source_name=microfono master=micro.monitor source_properties=device.description=microfono > /dev/null
sleep 0.5; pactl set-default-sink auriculares; pactl set-default-source microfono
pactl load-module module-loopback source=auriculares.monitor sink=micro latency_msec=60 > /dev/null
sleep 0.5
"$@"
