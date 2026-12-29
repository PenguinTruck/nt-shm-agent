CC64 ?= x86_64-w64-mingw32-gcc
CC32 ?= i686-w64-mingw32-gcc
CFLAGS ?= -O2 -Wall -Wextra -Icommon

ALL_TARGETS := nt-shm-agent.exe nt-vsock-rdp.exe nt-url-open.exe nt-tsf64.dll nt-tsf32.dll nt-video-agent.exe nt-agent.exe

all: $(ALL_TARGETS)

SHM_AGENT_SRCS := src/nt_shm_agent.c src/shm_whitelist.c src/shm_ime.c src/shm_cursor.c src/shm_input.c src/shm_geom.c src/shm_wgc.c src/shm_icon.c src/nt_audio_win.c common/audio_dsp.c

nt-shm-agent.exe: $(SHM_AGENT_SRCS) src/shm_agent_internal.h src/nt_audio_win.h common/audio_dsp.h common/shm_video.h common/shm_audio.h
	$(CC64) $(CFLAGS) -mwindows -o $@ $(SHM_AGENT_SRCS) -lsetupapi -ld3d11 -ldxgi -lruntimeobject -ldwmapi -lgdi32 -luser32 -lshell32 -lpropsys -lshlwapi -lwinmm -lavrt -ladvapi32 -lole32 -luuid

nt-vsock-rdp.exe: src/nt_vsock_rdp.c
	$(CC64) $(CFLAGS) -mwindows -o $@ $< -lws2_32

nt-url-open.exe: src/nt_url_open.c
	$(CC64) $(CFLAGS) -municode -mwindows -o $@ $< -lws2_32 -lshell32

nt-tsf64.dll: src/nt_tsf.c src/nt_tsf.def common/shm_video.h
	$(CC64) $(CFLAGS) -shared -o $@ src/nt_tsf.c src/nt_tsf.def -lole32 -loleaut32 -ladvapi32 -luser32 -luuid

nt-tsf32.dll: src/nt_tsf.c src/nt_tsf.def common/shm_video.h
	$(CC32) $(CFLAGS) -shared -Wl,--kill-at,--enable-stdcall-fixup -o $@ src/nt_tsf.c src/nt_tsf.def -lole32 -loleaut32 -ladvapi32 -luser32 -luuid

nt-video-agent.exe: src/nt_video_agent.c common/video_protocol.h
	$(CC64) $(CFLAGS) -mwindows -o $@ src/nt_video_agent.c -lws2_32 -lgdi32 -luser32 -ldwmapi

nt-agent.exe: src/nt_agent.c common/protocol.h
	$(CC64) $(CFLAGS) -o $@ src/nt_agent.c -lws2_32 -lgdi32 -luser32 -ldwmapi

clean:
	rm -f $(ALL_TARGETS)

.PHONY: all clean
