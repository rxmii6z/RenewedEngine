# Notes for AI agents

- **To add or change an engine**, follow [docs/AI_ENGINE_GUIDE.md](docs/AI_ENGINE_GUIDE.md). Engines, exhaust lines
  and cars are data (`data/*.json`): no C++ change is needed for them.
- Every field is described in [docs/DATA_FORMAT.md](docs/DATA_FORMAT.md). How the plugin works, with the game's
  addresses, is in [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md).
- **Build:** Visual Studio 2022, 32-bit only:
  ```
  cmake -S . -B build -A Win32
  cmake --build build --config Release
  ```
- **Check offline:** `build/Release/RenewedEngineTest data <car> out full|city|idle|pops|lift|limit` writes a WAV and a CSV.
  The last line must end with `finite`. You cannot hear the result, so ask a human to listen in game before you
  call a sound done.
- **Rules of the project:**
  - Everything is in English.
  - The engines are GTA-style, not real products.
  - No code or recordings are taken from other mods.
  - The game thread must never wait on the audio thread.
  - Every game address is for `gta_sa.exe` 1.0 US.
