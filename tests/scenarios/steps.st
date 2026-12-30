# step entry on an empty synth track, step edits, undo, delete, loop length
wait 300
tap HOME
turn ALGO 3
expect track 3
expect steps.3.0 0
tap SEQ
expect steps 1
tapkey w0
tapkey w4
tapkey w8
tapkey w12
expect steps.3.0 16
expect notes.3.0 4
shot steps_t4.png
# hold step 5 and raise its pitch two semitones
key w4 down
turn K1 2
turn K2 -10
shot steps_hold.png
key w4 up
expect notes.3.0 4
# a tap on a step with a note removes it
tapkey w8
expect notes.3.0 3
tap ENV
expect notes.3.0 4
# GLO + step deletes
press GLO
tapkey w0
release GLO
expect notes.3.0 3
# ARP + step 8: an 8-step loop
press ARP
tapkey w7
release ARP
expect steps.3.0 8
# ARP + OCT+: twice as long, notes copied
press ARP
tap OCT+
release ARP
expect steps.3.0 16
expect notes.3.0 2
tap PLAY
wait 1000
expect play.3 0
expect voices >0
tap PLAY
