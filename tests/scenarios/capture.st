# stopped: play a phrase, then SAVE (capture) makes a clip of it and plays it
wait 300
tap HOME
turn ALGO 3
holdkey w0 300
wait 200
holdkey w2 300
wait 200
holdkey w4 300
wait 200
holdkey w7 300
tap SAVE
wait 100
expect notes.3.0 4
expect steps.3.0 16
expect playing 1
shot capture.png
# playing: play over it on track 3 and capture again
turn ALGO -1
holdkey w0 100
wait 400
holdkey w4 100
wait 400
holdkey w7 100
wait 900
tap SAVE
wait 100
expect notes.2.1 3
expect play.2 1
tap PLAY
