# Create video

**Create video** makes a whole short video for you: pick several clips and a
song, and it chooses the moments, cuts them to the beat, moves the view, and
adds titles and a colour look. The result is a new project of ordinary clips,
keyframes, transitions and titles, so you can change every part of it. Your
clips and the project you had open stay as they are.

- [Making one](#making-one)
- [The styles](#the-styles)
- [How it picks the moments](#how-it-picks-the-moments)
- [Music](#music)
- [Good to know](#good-to-know)

## Making one

1. Choose **File ▸ Create video…**, or **Create video…** on the start screen
   or in the media sidebar's **Templates** tab.
2. **Add clips…**: 360° clips and flat videos, one or many. The open
   project's are there already. The more clips, the more varied the video.
3. Pick the **Style**, the **Music**, the **Length** and the **Shape**
   (vertical for Reels, TikTok and Shorts, horizontal for YouTube, or
   square). Write a **Title** and an **End title** if you want them.
4. Press **Create**. It reads each clip's motion data, which takes a few
   seconds for a long one on a memory card.

The new project opens in your projects folder, named after the style and the
date. Press `Space` to watch it, then [export](export.md) it as usual.

**Another version** (File menu, or the Templates tab) makes the video again
from the same choices with other moments, as another project. It's there
until you close orbis-reframe.

## The styles

| Style | What it looks like |
|---|---|
| **Lyric Ride** | One clip without a cut. Opens black with your video inside the title's words, a window opens on it, and the song's words come one by one, with flashes on the beat |
| **Velocity** | Races along and brakes to real time on the beat, with a flash and a shake on each hit, *Teal & orange* |
| **Beat Drop** | Builds up behind the title's letters, cuts to black and bursts into fast cuts where the music gets going |
| **Glitch Hype** | Huge words that jump apart in cyan and red, a shaking view, hard cuts, *Black & White*. Shows the song's words too |
| **Year Recap** | Opens with your video inside the year (or your title), then goes through the clips in order, with the name of each new month |
| **Moto Hype** | Fast cuts on the beat, whips from clip to clip, stretches that race and drop to real time, the title one word a beat, *Teal & orange* |
| **Road Trip** | The clips in the order you filmed them, with planets, sweeps, crossfades and the date, *Deep sky* |
| **Cinematic** | Long takes, slow moves, dips to black, *Faded film* |
| **Rider POV** | The road and the rider by turns, and both at once with a small pane |
| **Day Recap** | One moment of each clip, in order, with the date and time |

Slow motion is used only on clips filmed at 50 frames a second or more; at 30
it would stutter.

## The song's words

**Lyric Ride** and **Glitch Hype** put the song's words on the picture. Paste
them under **Lyrics**, or press **Open…** for a file:

- an **.lrc** or **.srt** file has times, so each word comes as it is sung;
- without times the words come one a beat, two when there are many.

A file with the song's name next to it (`song.mp3` and `song.lrc`) is picked
up by itself.

## Changing the effects

The black openings, windows and flashes are clips on the **Effects** track,
the words on **Titles**: move, trim, copy or delete them like any title, and
edit a word in the Overlay tab. A project with them opens only in this
version or later of orbis-reframe.

**Year Recap** goes by the date in a clip's file name (`VID_20260314_…`), or
the file's own date. Pick clips from every month you want in it.

## How it picks the moments

By the camera's motion sensor: corners, braking and accelerating count, and
standing still doesn't. A [highlight mark](timeline.md) set on the camera
while filming counts most. It then looks at each shot it chose, and takes
another where the picture is dark or the lens was covered. It doesn't know what is in the picture -- a view
worth showing or a face -- so look the result over and swap what doesn't
work: move the clip's trims to another moment, or delete it.

The road and the rider are told apart by the way the vehicle travels, also
read from the motion. If they come out swapped, set **Camera** to where the
front lens faces and make the video again.

## Music

The **Music** list shows the songs in the folder `orbis-reframe` inside your
Music folder; **Browse…** takes one from anywhere. The cuts follow the song's
beat, and the video starts where the music picks up just after the opening.
The clips' own sound is off under the song in *Moto Hype* and quiet in the
other styles: change it with the camera mic track's level and mute button. A
song without a steady beat, or no music, is cut at the style's own pace.

A song you can play isn't always one you may publish: sites like YouTube can
mute or claim a video with a copyrighted one.

## Good to know

- Clips filmed riding are steadied with **Lean follow**
  [stabilization](stabilization.md), ones filmed in the hand with **Horizon
  lock**.
- A video can't be longer than its song.
- Clips shorter than a second and a half are left out.
