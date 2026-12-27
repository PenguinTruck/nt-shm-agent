#ifndef NT_AUDIO_WIN_H
#define NT_AUDIO_WIN_H

#include <stdint.h>

/* Starts low-latency Windows WASAPI IAudioClient3 loopback + selectable Virtual Cable mic threads
 * using the 2 MB tail region (NT_AUDIO_SHM_OFFSET) of the existing 128 MB IVSHMEM mapping. */
void nt_audio_start(uint8_t *ivshmem_base);
void nt_audio_stop(void);

#endif /* NT_AUDIO_WIN_H */
