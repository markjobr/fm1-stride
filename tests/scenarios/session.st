# launching, copying and deleting clips and scenes in the session
wait 300
expect view 0
tapkey w0
wait 50
expect playing 1
expect play.0 0
# copy track 1 clip 1 to slot 3
press LFO
tapkey w0
tapkey w2
release LFO
expect steps.0.2 16
expect notes.0.2 22
# launch it: it waits for the bar
tapkey w2
wait 100
expect play.0 0
wait 2100
expect play.0 2
# copy scene 1 to scene 2, launch scene 2
press LFO
tapkey w8
tapkey w9
release LFO
expect steps.2.1 32
tapkey w9
wait 2100
expect play.1 1
expect play.2 1
shot session_s2.png
# delete clip 2 of track 1, the one playing: it stops
press GLO
tapkey w1
release GLO
expect steps.0.1 0
wait 100
expect play.0 -1
tap ENV
expect steps.0.1 16
# mute track 2 with black key 6
tapkey b5
wait 20
expect mute 2
tap PLAY
