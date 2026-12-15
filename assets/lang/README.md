# Translating Neuland

Every language is one JSON file. The game finds new files by itself; nothing has to be compiled.

## Quick start

1. `neuland --new-lang fr` creates `fr.json` with all texts, still empty. It goes into your own language folder:
   - Windows: `%APPDATA%\neuland\lang\`
   - Linux: `~/.local/share/neuland/lang/`
   - Flatpak: `~/.var/app/io.github.theinvisible.Neuland/data/neuland/lang/`
2. Set `"name"` to the name of the language in that language ("Français") and fill in the texts with any editor (UTF-8).
   Empty texts show in English, so you can play while you translate.
3. `neuland --lang fr` starts in your language. Or choose it under *Settings → General → Language*; choosing it again
   after switching to another language reloads the file.
4. `neuland --check-lang fr` lists what is missing, unknown or wrong.
5. To share it, send the file or open a pull request that adds it to `assets/lang/`.

The file name is the code: `fr`, or `pt_BR` for a regional variant. With "Automatic" the game takes the language of the
operating system: `pt_BR`, then `pt`, then English. A file in your own folder replaces a shipped one of the same name.

## The file

```json
{
  "name": "Deutsch",
  "plural": "one-other",
  "texts": {
    "Demolish": "Abreißen",
    "Capacity %d per good": "Kapazität %d je Ware",
    "cargo|Load": "Laden"
  }
}
```

- **Left is the key, never change it.** It is the English text of the game.
- **`context|text`:** the part before the bar only explains where the text is used. Translate what follows it.
- **Placeholders** such as `%d` (number), `%s` (text) and `%.1f` (decimal number) must all appear in the translation.
  If your language needs another order, number them: `"%s (ship %u)"` → `"(%2$u) %1$s"`. `%%` is a percent sign.
  A text with wrong placeholders is reported and shows in English. It cannot crash the game.
- **Spaces** at the beginning or end belong to the text.
- **Keep it short.** Buttons and the side bar are narrow; texts that are too long are cut off with "…".
- **Characters:** the font (Inter) covers Latin, Cyrillic and Greek. Chinese, Japanese, Korean, Arabic and Hebrew do not
  work yet.

## Plural

Texts with a number come in pairs, `"%d cart"` and `"%d carts"`. `"plural"` says when which one is used:

| `"plural"` | singular key | plural key | Languages |
|---|---|---|---|
| `one-other` | 1 | everything else | German, English, Spanish, Italian, Dutch, ... |
| `zero-one` | 0, 1 | everything else | French, Brazilian Portuguese |
| `none` | – | always | Turkish, Hungarian, ... |
| `polish` | 1 | list: 2–4, 22–24, ... / the rest | Polish |
| `czech` | 1 | list: 2–4 / the rest | Czech, Slovak |
| `east-slavic` | 1, 21, 31, ... | list: 2–4, 22–24, ... / the rest | Russian, Ukrainian, Serbian, Croatian |

Where the table says *list*, the plural key takes several texts: `"%d carts": ["%d wozy", "%d wozów"]`.
