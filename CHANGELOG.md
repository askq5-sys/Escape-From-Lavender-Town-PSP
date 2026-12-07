# Changelog

## v1.1.0

- Reduced PSP-1000 CPU/bus clocks to 222/111 MHz; preserve 30 Hz game logic.
- Optimized scanline rendering, blending, scaling and unchanged-frame skipping; added DMA framebuffer transfers with CPU fallback.
- Cached compressed audio when memory permits, with streaming fallback and preopened story tracks.
- Improved audio mixing with smooth sound transitions, limiter headroom and reduced typing clicks; improved introductory music using VBR MP3.
- Improved normal-world dialogue wrapping and alignment; updated the ending prompt to HOME.
- HOME is the sole default cursed-world binding; Square is free for remapping.
- Removed runtime logging, profiling and screenshot capture. Only control settings are saved.

## v1.0.0 (first public release, based on v0.1.9)

- Native PSP port with all seven story rooms and the original gameplay progression.
- PSP-1000 memory and rendering optimizations, tested on physical hardware.
- Configurable controls, display scaling and screenshot capture.
- Native-resolution text, sequential introduction hints and pulsing button-remap selection.
- Streamed MP3 audio and lossless LZ4 graphics; generated resources reduced to approximately 10 MiB.
- XMB icon support.
- Reproducible asset preparation from the supported original executable, without distributing the extracted resources.
