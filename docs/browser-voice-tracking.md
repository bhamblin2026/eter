# Voice tracking in the browser

A phone, tablet or laptop can record speech between the songs of the coming hours, without installing anything. The device downloads the hour with the
end and the beginning of the songs, records your voice while you hear them, and sends only the voice back.

## Turning it on

1. *Settings → Remote microphone → Voice track from the browser*: tick it. The page uses the HTTPS server of the remote microphone, so that is turned
   on too (see [Remote microphone](remote-microphone.md) for the certificate and for use outside the local network).
2. *Pair for voice tracking…*: give the device a name and choose its rights, then scan the QR code or open the address ending in `/vt`.
   A device that is already paired gets the right under *Paired devices and rights…*.

| Right | What happens to a recording |
|---|---|
| Voice track from the browser | It waits in the studio for approval. This is the default. |
| Its voice tracks need no approval | It goes into the playlist by itself, if its place is still there and nothing is locked. |

## Recording

![On the phone: an hour, recording, and after sending](screenshots/voice-track-phone.png)

1. Choose the hour. Every place between two items where speech may go has a *Record* button. There is no place inside a block, a protected programme or a
   locked order, next to a stream, and between two items of which neither is music.
2. *Start*: you hear the last 15 seconds of the previous song. Speak when you want to.
3. *Start the next song* starts the next one under your voice; the page counts down to the singing if the song has an intro time.
   Without it the next song starts when you finish speaking.
4. *Finish recording*, then *Listen* plays the whole transition. *Done* keeps it on the device.
5. *Send* sends everything that is ready. A broken upload continues where it stopped.

Use headphones, otherwise the songs get into the recording. The silence before and after the speech is cut off by itself. A recording can be five
minutes long. Keep the screen on: a locked phone turns the microphone off.

**Without a connection**: once an hour says *downloaded*, you can record it without a network and send later. Reopening the page offline also works, but
only with a certificate the browser trusts (Tailscale or your own); with Éter's own certificate keep the page open.

## In the studio

![Received voice tracks](screenshots/voice-track-inbox.png)

A *Voice tracks (n)* button appears next to the playlist while something waits; the list also opens from *Tools → Received voice tracks…*. There you can
listen, approve or reject. The sender sees the result.

- If the speech ends, or the next song starts, before the previous song is over, the voice goes **over the transition**, like one made in the Mix editor.
- If the speech runs beyond the previous song, it becomes **a row of its own**, with a transition on both sides.
- These transitions are played as they were recorded; the automatic mix does not recalculate them.
- If the playlist has changed there meanwhile, or the place is already cued or locked, the recording always waits, even from a device that needs no
  approval. Approving it by hand puts it after the previous item, or before the next one. If neither is there any more, it goes to the library only.
- The recordings are in the *voice track* category of the library. They are levelled to the target loudness if measuring new items is turned on.
  *For one use* deletes them after they have played.

A voice over a transition starts by itself in Auto mode, as with any voice track of the Mix editor.
