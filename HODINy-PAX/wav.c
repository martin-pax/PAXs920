#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/soundcard.h>

#define WAV_HEADER_SIZE 44

// Function prototypes
void playWavFile(const char *filename);

int _init() {
    playWavFile("tada.wav");
    return 0;
}

// Function to set sound device parameters
void ioset(int request, int val, int dsp_fd) {
    int res = ioctl(dsp_fd, request, &val);
    if (res == -1) {
        perror("ioctl error");
        exit(EXIT_FAILURE);
    }
}

// Function to play WAV file on sound device
void playWavFile(const char *filename) {
    int dsp_fd;
    ssize_t bytes_read;
    uint8_t buf[1024];  // Buffer for reading from WAV file

    // Open sound device for writing
    dsp_fd = open("/dev/snd/dsp", O_WRONLY);
    if (dsp_fd < 0) {
        perror("Cannot open /dev/snd/dsp");
        exit(EXIT_FAILURE);
    }

    // Set non-blocking mode for sound device
    int flags = fcntl(dsp_fd, F_GETFL, 0);
    fcntl(dsp_fd, F_SETFL, flags | O_NONBLOCK);

    // Open WAV file for reading
    FILE *wav_file = fopen(filename, "rb");
    if (!wav_file) {
        perror("Cannot open WAV file");
        exit(EXIT_FAILURE);
    }

    // Read WAV header to get audio parameters
    uint8_t header[WAV_HEADER_SIZE];
    bytes_read = fread(header, 1, WAV_HEADER_SIZE, wav_file);
    if (bytes_read != WAV_HEADER_SIZE) {
        perror("Error reading WAV header");
        exit(EXIT_FAILURE);
    }

    // Get audio parameters from WAV header
    int sample_rate = *(int *)&header[24];
    int channels = *(short *)&header[22];
    int sample_bits = *(short *)&header[34];

    // Configure sound device parameters
    ioset(SOUND_PCM_WRITE_BITS, sample_bits, dsp_fd);
    ioset(SOUND_PCM_WRITE_CHANNELS, channels, dsp_fd);
    ioset(SOUND_PCM_WRITE_RATE, sample_rate, dsp_fd);

    // Play WAV data from file
    while ((bytes_read = fread(buf, 1, sizeof(buf), wav_file)) > 0) {
        ssize_t bytes_written = write(dsp_fd, buf, bytes_read);
        if (bytes_written < 0) {
            perror("Error writing to /dev/snd/dsp");
            break;
        }
        usleep(1000);  // Sleep to control the sound rate
    }

    // Close sound device and WAV file
    close(dsp_fd);
    fclose(wav_file);
}

