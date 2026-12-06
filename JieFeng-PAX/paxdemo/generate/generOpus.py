from moviepy.editor import AudioFileClip


def convert_mp4_to_opus(mp4_file, opus_file):
    # Načtení zvukové stopy z MP4 souboru
    audio_clip = AudioFileClip(mp4_file)

    # Uložení zvukového souboru ve formátu OPUS
    audio_clip = audio_clip.volumex(1.0)  # Optional: adjust volume if needed
    audio_clip = audio_clip.set_fps(48000)  # Nastavení vzorkovací frekvence
    audio_clip.write_audiofile(opus_file, codec='libopus', ffmpeg_params=["-ac", "1"])  # Mono

    # Uvolnění zdrojů
    audio_clip.close()

# Příklad použití
if __name__ == "__main__":
    mp4_file = "karel-gott-bila-oficialni-video.mp4"  # Zde zadej cestu k MP4 souboru
    opus_file = "vystup.opus"      # Zde zadej cestu pro uložený OPUS soubor
    convert_mp4_to_opus(mp4_file, opus_file)
