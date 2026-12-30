# edits save themselves once stopped, and survive a restart
wait 300
tap HOME
turn ALGO 3
tap SEQ
tapkey w0
tapkey w3
turn PRESET 2
wait 50
expect preset 8
tap SEQ
turn K1 5
wait 2000
reboot
wait 300
expect track 3
expect notes.3.0 2
expect preset 8
expect notes.0.0 22
tap ENV
