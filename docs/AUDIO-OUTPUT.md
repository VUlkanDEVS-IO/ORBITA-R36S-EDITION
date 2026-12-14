# Audio output contract

The SDL audio device is opened as 48 kHz, signed 16-bit stereo. WebRTC's Opus
media callback calls orbita_audio_push_opus() with one depacketized Opus frame.
Decoding happens on the producer/media thread; the SDL callback only copies
from a bounded single-producer/single-consumer PCM ring and fills silence on
underrun. The queue is lock-free in the steady state and drops new decoded
frames rather than blocking the real-time media thread.

This is an output sink and Opus decoder, not yet wired to the upstream WebRTC
receiver. RTP sequence/timestamp reordering and packet-loss concealment must
be provided by the receiver/jitter layer before this API is called.
