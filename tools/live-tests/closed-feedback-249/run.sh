#!/bin/bash
T=$1
P=/tmp/claude-0/s/203001835780/scratchpad/r249
mkdir -p $P/$T
: > $P/$T/cmds.txt
unset ALSA_CONFIG_PATH TMPDIR
export HOME=$P/home JACK_DEFAULT_SERVER=r249 DISPLAY=:92 \
  WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
  HOSTAGE_LOG=1 HOSTAGE_CMD_FILE=$P/$T/cmds.txt HOSTAGE_WEB_ROOT=/tmp/claude-0/s/203001835780/scratchpad/wtr249/CE/web/dist
exec /tmp/claude-0/s/203001835780/scratchpad/build-r249-h/HoSTage > $P/$T/hostage.log 2>&1
