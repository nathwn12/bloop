# Bloop

Windows x64 tray recorder with continuous replay, recording and screenshots. Use the tray menu to open settings or quit. Closing the window keeps replay active.

Hardware video selection tries AV1, HEVC and H.264. Automatic bitrate scales with encoded pixel count, frame rate and codec. Hardware support and driver behavior determine which encoder opens. Resolution presets preserve aspect ratio.

MP4 uses hybrid fragmentation when supported and fragmented MP4 otherwise. The first audio track is the playback mix. Opus is preferred with AAC fallback, stereo at 48 kHz. The mix and non-microphone sources target 128 kb/s each, the microphone 96 kb/s. Separate tracks increase total file size.

See [build instructions](PUBLISH.md).
