# Voice-over and subtitles

orbis-reframe can read a text aloud for you: a natural voice, made by the
online service [ElevenLabs](https://elevenlabs.io), with subtitles that
follow it word by word. The voice becomes an ordinary audio file in your
project and the subtitles ordinary titles, so you can move, change or delete
them like anything else.

You need an ElevenLabs account and an internet connection to *make* a voice.
Playing and exporting the project later needs neither.

## Connecting your account

1. Put a clip on the timeline, then open **Media ▸ Voice-over from text…**.
2. Press **Get a key…**: your ElevenLabs account opens in the browser. Create
   an API key there. If you limit what the key may do, leave it **Text to
   Speech**, **Voices** (read) and **User** (read).
3. Paste it in the window and press **Connect**.

The key is kept on your computer: in Windows' Credential Manager, or on
Linux in a file only you can read. It is never in your projects.
**Disconnect** forgets it. The top of the window shows how many credits your
plan has left.

The free plan has a small number of credits a month, and doesn't allow
commercial use, such as videos for a business: see ElevenLabs' own terms.

## Making a voice-over

1. Put the playhead where the voice should start, and open
   **Media ▸ Voice-over from text…**.
2. Choose a voice. Filter by language, women or men, or search with a word
   or two. **Listen to this voice**, or a double-click, plays its sample and
   takes no credits. **My voices** lists ElevenLabs' basic voices and the ones
   saved in your account. On the free plan only these can be used: the voices
   under **All voices**, marked *paid plans*, need a paid one.
3. Write the text, up to 5000 letters at a time. Commas and full stops make
   the voice pause.
4. Press **Make the voice**. This takes credits, about one a letter. The
   result plays as soon as it is ready.
5. Press **Add to the video**.

| Setting | What it does |
|---|---|
| **Quality** | **Natural** is even and dependable. **Newest** is ElevenLabs' latest model. **Acted** has more feeling, and takes directions in square brackets, such as `[whispers]` or `[laughs]`, which aren't shown in the subtitles. **Economical** takes about half the credits. |
| **Manner** | **Lively** varies more, **Calm and even** less. |
| **Speed** | From 0.7 to 1.2 times. |

If you change the text, the voice or a setting afterwards, make the voice
again to add it. Changing the subtitles needs no new voice.

The voice goes on an audio track with room for it; music stays where it is.
Turn the music down under the voice in the **Audio** tab
([Audio](audio.md)). `Ctrl+Z` takes the voice and its subtitles back in one
step. If the voice is longer than what is left of the video, it is cut off
at the end.

## Subtitles

| Setting | What it does |
|---|---|
| **Add subtitles in time with the voice** | Untick it for the voice alone. |
| **Show** | **A few words** (up to three), **Word by word**, or **Whole lines**. |
| **Style** | **Bold**, **Yellow**, **On a box** and **Discreet** are plain; the others are the title designs ([Titles](titles.md)). |

They land on an overlay track named *Subtitles*. Click one to change its
text, font or colour in the **Overlay** tab.

The sound is saved in the project's `voice/` folder, with the subtitles
beside it as an `.srt` file, for sites that take subtitles of their own. For
a project file without a folder they go to `orbis-reframe/voice` in your
music folder.

## What is sent

Only while this window is open, and only to ElevenLabs: your key, what you
search for, and the text you ask it to speak. Your videos, sounds and
projects stay on your computer.
