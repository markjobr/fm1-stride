# REC on an empty slot: the transport starts, the clip grows a bar at a time until REC again
wait 300
tap HOME
turn ALGO 3
tap REC
wait 50
expect rec 1
expect playing 1
expect steps.3.0 16
# 120 BPM: a bar is 2 s; play a note on each beat for 5 s
holdkey w0 200
wait 300
holdkey w2 200
wait 300
holdkey w4 200
wait 300
holdkey w7 200
wait 300
wait 2000
holdkey w0 400
wait 1200
expect steps.3.0 48
tap REC
expect rec 0
expect notes.3.0 5
shot record.png
wait 2100
expect steps.3.0 48
tap PLAY
