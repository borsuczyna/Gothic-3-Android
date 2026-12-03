# Notice / Informacja prawna

**Gothic 3** and **Gothic 3: Forsaken Gods** are trademarks and copyrighted works of
**THQ Nordic GmbH** (Vienna, Austria). The games were developed by Piranha Bytes.
This project is not affiliated with, endorsed, sponsored or approved by THQ Nordic
or Piranha Bytes.

Gothic-3-Android is an independent, fan-made reimplementation of an engine able to
load Gothic 3 data files. It is written from scratch and is distributed under the
MIT license (see `LICENSE`).

- This repository and its releases **do not contain any game data** (archives,
  meshes, textures, sounds, texts, scripts) and **no code or binaries** of the
  original game.
- To use the project you need **your own, legally purchased copy** of Gothic 3
  (e.g. Steam or GOG). The application reads the files from your installation.
- Please do not upload or share files from the original game (`.pak`, extracted
  `.xcmsh`, `.ximg`, `.tple`, etc.) in issues, pull requests or releases.

---

**Gothic 3** i **Gothic 3: Zmierzch Bogów** są znakami towarowymi i utworami chronionymi
prawem autorskim należącymi do **THQ Nordic GmbH**. Gry stworzyło studio Piranha Bytes.
Projekt nie jest powiązany z THQ Nordic ani Piranha Bytes ani przez nie wspierany.

- Repozytorium i wydania **nie zawierają żadnych danych gry** ani kodu oryginalnej gry.
- Do uruchomienia potrzebna jest **własna, legalnie kupiona kopia** Gothic 3 (Steam, GOG).
- Prosimy nie umieszczać plików z oryginalnej gry w zgłoszeniach, PR-ach ani wydaniach.

---

## Third-party code

- [Tempest](https://github.com/Try/Tempest) (MIT) – renderer and Android backend, fetched into `lib/Tempest`.
- `patches/tempest-opengothic.patch` and `cmake/tempestpatch.cmake` come from
  [OpenGothic-Android](https://github.com/matixds99/OpenGothic-Android) (MIT).
- [miniz](https://github.com/richgel999/miniz) (MIT) – zlib decompression, `lib/miniz`.
- `shader/link_shaders.cmake` comes from the examples of Tempest (MIT).
