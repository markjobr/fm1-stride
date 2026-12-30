# boot into the demo set, look at the session, play scene 1, record a bit of audio
wait 300
shot session0.png
state
wav tour.wav
tap PLAY
wait 2000
expect playing 1
expect play.0 0
shot session_playing.png
leds
tap HOME
wait 100
expect view 1
shot note_drums.png
turn ALGO 1
wait 100
expect track 1
shot note_synth2.png
tap SEQ
wait 100
shot steps_synth2.png
tap SEQ
turn ALGO 1
wait 1500
shot note_synth3.png
wavstop
state
tap PLAY
wait 200
expect playing 0
