#!/bin/sh
# DES8168EVM: user-verified P2 line input, stereo Line1, unity capture gain.
# Manual maintenance only; normal boot restores /etc/asound.state via alsa-state.
# Only configure capture; leave headphone/line playback levels unchanged.
set -eu
amixer cset name='Left PGA Mixer Mic3L Switch' off
amixer cset name='Right PGA Mixer Mic3R Switch' off
# Crossed capture routes caused read I/O errors on this board. Correct channel
# identity in the ARM capture adapter, not by crossing the PGA inputs.
amixer cset name='Left PGA Mixer Line1R Switch' off
amixer cset name='Right PGA Mixer Line1L Switch' off
amixer cset name='Left PGA Mixer Line1L Switch' on
amixer cset name='Right PGA Mixer Line1R Switch' on
amixer cset name='PGA Capture Volume' 0,0
amixer cset name='PGA Capture Switch' on,on
