# Origin and licence of the sound assets

Every file under `assets/audio/` was generated locally with open-weight models, through the gamesound MCP server
(devlog 100). Prompts, seeds and parameters are listed in full in
[`tools/gen-audio/clips.json`](../../tools/gen-audio/clips.json); `tools/gen-audio/post.py` turns the raw takes into
the game files.

## ACE-Music-V1-Flash — ACE Music v1 Flash Community License

| Files | |
|---|---|
| `music/morgen.ogg`, `music/pastorale.ogg`, `music/seefahrt.ogg`, `music/adagio.ogg`, `music/menuett.ogg`, `music/abend.ogg` | Playlist |
| `sfx/levelup.ogg` | Advancement fanfare |

Model: [`ACE-Music/ACE-Music-V1-Flash`](https://huggingface.co/ACE-Music/ACE-Music-V1-Flash). The code is under the
Apache 2.0 licence, the weights under the **ACE Music v1 Flash Community License**. It allows commercial use of the
generated music; offering the model itself as a music generation service to others needs a separate licence.

## Stable Audio 3 Medium — Stability AI Community License

| Files | |
|---|---|
| `amb/*.ogg` (15 loops) | Terrain beds and building point sources |
| `sfx/build.ogg`, `sfx/demolish.ogg`, `sfx/error.ogg` | Feedback sounds |

Model: [`stabilityai/stable-audio-3-medium`](https://huggingface.co/stabilityai/stable-audio-3-medium), weights under
the [**Stability AI Community License**](https://stability.ai/community-license-agreement).

What that means in practice:

- **The outputs belong to whoever generates them.** The generated sounds may be used commercially and distributed.
- **Commercial use is free up to USD 1 million of annual revenue.** Above that, Stability requires an Enterprise
  licence.
- **Attribution is required when distributing.** That is why the notice below is in this file and in the
  [README](../../README.md).

> **Powered by Stability AI**
>
> Parts of the sound assets of this project were generated with Stable Audio 3 Medium, licensed under the
> Stability AI Community License, Copyright © Stability AI Ltd.

## No longer used

- **ACE-Step 1.5 (MIT) and Stable Audio 3 Small SFX** (Stability AI Community License) produced the sounds from
  August to December 2026 (devlog 023): four chamber-music tracks, the loops and the feedback sounds.
- **AudioCraft Plus** (MusicGen `large`, AudioGen `medium`) produced the first version until August 2026. Its weights
  are under **CC-BY-NC 4.0**, which excludes commercial use — hence the first regeneration.

Nothing of either is left in the working tree; the old files remain in the **git history**.
