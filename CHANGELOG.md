## v0.1.0 (2027-01-01)

### Fix

- show measured speeds in the model download popup

## v0.1.0-beta.1 (2027-01-01)

### Feat

- split fewer windows at once on computers with less memory
- install to Program Files by default, with the current user as the other choice
- Windows installer, and packages for users and MG Launcher from a version tag
- steady memory for long recordings, and the last gaps from the spec check
- Stem Fission on AMD graphics cards
- optional GPU support for the Demucs models on Windows
- measured Demucs speeds for Windows, and time for High quality in the test
- download and use all four Demucs models in the app
- run the Fast, High quality and Extended Demucs models on the CPU and GPU
- Stem Fission with a guided, optional Python setup
- build and run on Windows
- import the audio of a YouTube video
- split on the GPU, with the CPU as the other choice
- Muck monster interface
- playback engine, FLAC and rate export, and results that survive a failed job

### Fix

- keep a chosen Mac signing identity, and name every catalog pin to update
- cancel exports at once, and clear export folders left by a crash
- warn about damaged recordings, run on other Macs, export WAVs over 4 GB
- name the Visual C++ runtime that PyTorch needs on Windows
- give each stem the name of the sound it holds
- give each stem the name of the sound it holds
- make local separation, cancel and export work end to end

### Perf

- split several windows at once on the CPU
- run Stem Fission in 16-bit on the GPU, and give honest speed and memory
